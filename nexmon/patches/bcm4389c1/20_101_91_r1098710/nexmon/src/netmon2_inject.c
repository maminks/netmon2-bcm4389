/***************************************************************************
 *
 *   netmon2 — raw 802.11 frame injection for BCM4389c1, fw 20.101.91
 *
 *   This file is part of netmon2.
 *
 *   netmon2 is free software: you can redistribute it and/or modify
 *   it under the terms of the GNU General Public License as published by
 *   the Free Software Foundation, either version 3 of the License, or
 *   (at your option) any later version.
 *
 *   netmon2 is distributed in the hope that it will be useful,
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *   GNU General Public License for more details.
 *
 *   You should have received a copy of the GNU General Public License
 *   along with netmon2. If not, see <http://www.gnu.org/licenses/>.
 *
 **************************************************************************/

/*
 * Injection entry point.
 *
 *   patch site : 0x284AE4  (wlc_doioctl_patch, first instruction push.w)
 *   method     : the 4-byte prologue is replaced by a branch to
 *                netmon2_doioctl_hook, which replays the prologue and either
 *                handles NEX_INJECT_FRAME (408) or continues at 0x284AE8.
 *                Because the branch is a "b" (not "bl"), lr still holds the
 *                caller's return address, so the handler can return normally.
 *
 *   ioctl 408 buffer: TLV { u16 len; u16 type; u8 frame[] } (len includes the
 *   4-byte header); several TLVs may follow; an optional radiotap prefix is
 *   removed when present.
 */

#pragma NEXMON targetregion "patch"

#include <firmware_version.h>
#include <patcher.h>

typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned int   u32;

/* firmware addresses (20.101.91) */
#define A_HND_PKT_GET       0x000160DCu   /* void *hnd_pkt_get(osh, len)      */
#define A_WLC_SENDCTL       0x000A66B0u   /* int wlc_sendctl(wlc,p,qi,scb,..) */
#define A_WLC_LIFETIME_SET  0x00283794u   /* wlc_lifetime_set(wlc, p, life)   */
#define A_WLC_SEND_Q        0x00304AB4u   /* wlc_send_q(wlc, qi)              */
#define A_OTHER_WLC         0x00156280u   /* wlc_rsdb_get_other_wlc(wlc)      */
#define A_DOIOCTL_BODY      0x00284AE8u   /* after the original push.w        */

#define NEX_INJECT_FRAME    408
#define IOCTL_SUCCESS       0

#define TXOFF               256           /* txparams + d11txh headroom       */
#define MAX_INJ_LEN         1600
#define LIFETIME_MS         0x7d000u      /* as in wlc_sendnulldata           */
#define RATES_RATE_6M       12            /* 6 Mbit/s in 500 kbit/s units     */

/* wlc_info / wlcband / scb */
#define WLC_OSH             0x004
#define WLC_BAND            0x024
#define WLC_MONITOR         0x120
#define WLC_ACT_QUEUE       0x31c
#define BAND_HWRS_SCB       0x010
#define SCB_BSSFCFG         0x00c

/* sk_buff */
#define SKB_OFFSETS         0x004
#define SKB_DATA            0x008
#define SKB_LEN             0x00c

typedef void *(*fn_pktget)(void *osh, u32 len);
typedef void  (*fn_lifetime)(u32 wlc, void *p, u32 life);
typedef int   (*fn_sendctl)(u32 wlc, void *p, void *qi, void *scb,
                            u32 fifo, u32 rspec, int enq_only);
typedef void  (*fn_sendq)(u32 wlc, void *qi);
typedef void *(*fn_other)(u32 wlc);

void netmon2_inject_c(u32 wlc, u8 *arg, int len);

__attribute__((naked))
void
netmon2_doioctl_hook(void)
{
	asm(
		"push.w {r4, r5, r6, r7, r8, sb, sl, lr}\n"
		"cmp    r1, %c0\n"
		"bne    1f\n"
		"mov    r1, r2\n"
		"mov    r2, r3\n"
		"bl     netmon2_inject_c\n"
		"movs   r0, #0\n"
		"pop.w  {r4, r5, r6, r7, r8, sb, sl, pc}\n"
		"1:\n"
		"b.w    %c1\n"
		: : "i"(NEX_INJECT_FRAME), "i"(A_DOIOCTL_BODY));
}

__attribute__((at(0x284AE4, "", CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710)))
BPatch(netmon2_doioctl, netmon2_doioctl_hook);

/* RSDB: the monitor may be enabled on the other wlc instance */
static u32
pick_wlc(u32 wlc)
{
	void *other;

	if (*(u32 *)(wlc + WLC_MONITOR))
		return wlc;

	other = ((fn_other)(A_OTHER_WLC | 1u))(wlc);
	if (other && *(u32 *)((u32)other + WLC_MONITOR))
		return (u32)other;

	return 0;
}

static int
inject_one(u32 wlc0, const u8 *fr, int flen)
{
	u8 *p;
	volatile u8 *dst;
	u32 osh, wlc;
	void *band, *scb, *qi;
	int i;

	if (flen < 10 || flen > MAX_INJ_LEN)
		return -1;

	wlc = pick_wlc(wlc0);
	if (!wlc)
		return -1;

	osh  = *(u32 *)(wlc + WLC_OSH);
	band = *(void **)(wlc + WLC_BAND);
	if (!osh || !band)
		return -1;

	scb = *(void **)((u8 *)band + BAND_HWRS_SCB);
	qi  = *(void **)(wlc + WLC_ACT_QUEUE);
	if (!scb || !qi)
		return -1;
	if (!*(u32 *)((u8 *)scb + SCB_BSSFCFG))
		return -1;

	p = ((fn_pktget)(A_HND_PKT_GET | 1u))((void *)osh, (u32)(flen + TXOFF));
	if (!p)
		return -1;

	/* pkttag (0x20..0x3b) and flags: hnd_pkt_get does not clear them and
	 * wlc_sendctl reads the bsscfg index at pkt+0x25. */
	for (i = 0; i < 0x2c; i++)
		((volatile u8 *)p)[0x10 + i] = 0;

	*(u8 **)(p + SKB_DATA) += TXOFF;
	*(u32 *)(p + SKB_OFFSETS) += TXOFF;
	*(u16 *)(p + SKB_LEN) = (u16)flen;
	dst = *(volatile u8 **)(p + SKB_DATA);

	for (i = 0; i < flen; i++)
		dst[i] = fr[i];

	((fn_lifetime)(A_WLC_LIFETIME_SET | 1u))(wlc, p, LIFETIME_MS);

	i = ((fn_sendctl)(A_WLC_SENDCTL | 1u))(wlc, p, qi, scb, 0, RATES_RATE_6M, 0);
	((fn_sendq)(A_WLC_SEND_Q | 1u))(wlc, qi);

	return i ? 0 : -1;
}

void
netmon2_inject_c(u32 wlc, u8 *arg, int len)
{
	int used = 0;

	if (!arg || len < 4)
		return;

	while (len - used >= 4) {
		u16 tl = (u16)(arg[used] | (arg[used + 1] << 8));
		const u8 *fp;
		int flen;

		if (tl < 4 || tl > len - used)
			break;

		fp = arg + used + 4;
		flen = tl - 4;

		/* optional radiotap prefix */
		if (flen >= 8 && fp[0] == 0) {
			u16 it = (u16)(fp[2] | (fp[3] << 8));
			if (it >= 8 && it <= flen) {
				fp += it;
				flen -= it;
			}
		}

		if (flen >= 10)
			inject_one(wlc, fp, flen);

		used += tl;
	}
}
