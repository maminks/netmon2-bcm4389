/* inject_hook.c ??? NEX_INJECT_FRAME (408) ?????? BCM4389c1 fw 20.101.91.
 *
 * ??????: 0x284AE4 (wlc_doioctl_patch). ???????????????? ?????????????????? ????????????, ??????
 * cmd==408 ?????????? inject_c, ?????????? ???????????? ???? 0x284AE8.
 *
 * ??????????????????????: ???????????????? ?? ?????????????????? ???????????????? (CNT).
 *   [0] inject_c         [1] inject_one      [2] reject
 *   [3] monitor(incoming)[4] other wlc       [5] monitor(other)
 *   [6] final wlc        [7] chanspec(final) [8] flen
 *   [9] scb              [10] sendctl calls  [11] sendctl ret
 */

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define A_HND_PKT_GET   0x000160DCu
#define A_WLC_SENDCTL   0x000A66B0u
#define A_WLC_LIFETIME  0x00283794u
#define A_OTHER_WLC     0x00156280u
#define A_WLC_SENDQ     0x00304AB4u

#define TXOFF           256
#define MAX_INJ_LEN     1600
#define LIFETIME_MS     0x7d000u

#define WLC_MONITOR     0x120
#define WLC_OSH         0x04
#define WLC_BAND        0x24
#define WLC_CHANSPEC    0x23a
#define WLC_ACT_QUEUE   0x31c
#define BAND_HWRS_SCB   0x10
#define SCB_BSSFCFG     0x0c

#define SKB_OFFSETS     0x04
#define SKB_DATA        0x08
#define SKB_LEN         0x0c

#define CNT             ((volatile u32 *)0x320FA0)

typedef void *(*f_pktget)(void *osh, u32 len);
typedef void  (*f_life)(u32 wlc, void *p, u32 life);
typedef int   (*f_sendctl)(u32 wlc, void *p, void *qi, void *scb,
                           u32 fifo, u32 rspec, int enq_only);
typedef void *(*f_other)(u32 wlc);
typedef void  (*f_sendq)(u32 wlc, void *qi);

__attribute__((naked))
void inject_entry(void)
{
	__asm__ volatile(
		"push.w {r4, r5, r6, r7, r8, sb, sl, lr}\n"
		"cmp    r1, #0x198\n"          /* 408 */
		"bne    1f\n"
		"mov    r1, r2\n"
		"mov    r2, r3\n"
		"bl     inject_c\n"
		"movs   r0, #0\n"
		"pop.w  {r4, r5, r6, r7, r8, sb, sl, pc}\n"
		"1:\n"
		"b.w    0x284AE8\n"
	);
}

void inject_c(u32 wlc, u8 *arg, int len);

/* RSDB: ?????????????? ?????? ???????? ?????????????? ???? ???????????? wlc */
static u32 pick_wlc(u32 wlc)
{
	void *o;
	u32 m = *(u32 *)(wlc + WLC_MONITOR);

	CNT[3] = m;
	if (m)
		return wlc;

	o = ((f_other)(A_OTHER_WLC | 1u))(wlc);
	CNT[4] = (u32)o;
	if (!o)
		return 0;

	m = *(u32 *)((u32)o + WLC_MONITOR);
	CNT[5] = m;
	if (!m)
		return 0;

	return (u32)o;
}

static int inject_one(u32 wlc0, const u8 *fr, int flen)
{
	u8 *p;
	volatile u8 *dst;
	u32 osh, wlc;
	void *band, *scb, *qi;
	int i;

	CNT[1]++;

	if (flen < 10 || flen > MAX_INJ_LEN) {
		CNT[2]++;
		return -1;
	}
	CNT[8] = (u32)flen;

	wlc = pick_wlc(wlc0);
	if (!wlc) {
		CNT[2]++;
		return -1;
	}
	CNT[6] = wlc;
	CNT[7] = (u32)(*(u16 *)(wlc + WLC_CHANSPEC));

	osh = *(u32 *)(wlc + WLC_OSH);
	band = *(void **)(wlc + WLC_BAND);
	if (!osh || !band) {
		CNT[2]++;
		return -1;
	}

	scb = *(void **)((u8 *)band + BAND_HWRS_SCB);
	qi = *(void **)(wlc + WLC_ACT_QUEUE);
	if (!scb || !qi) {
		CNT[2]++;
		return -1;
	}
	if (!*(u32 *)((u8 *)scb + SCB_BSSFCFG)) {
		CNT[2]++;
		return -1;
	}
	CNT[9] = (u32)scb;

	p = ((f_pktget)(A_HND_PKT_GET | 1u))((void *)osh, (u32)(flen + TXOFF));
	if (!p) {
		CNT[2]++;
		return -1;
	}

	/* pkttag (0x20..0x3b) ?? flags (0x10): hnd_pkt_get ???? ???? ????????????,
	 * ?? wlc_sendctl ???????????? bsscfg-???????????? ?? pkt+0x25 */
	for (i = 0; i < 0x2c; i++)
		((volatile u8 *)p)[0x10 + i] = 0;

	*(u8 **)(p + SKB_DATA) += TXOFF;
	*(u32 *)(p + SKB_OFFSETS) += TXOFF;
	*(u16 *)(p + SKB_LEN) = (u16)flen;
	dst = *(volatile u8 **)(p + SKB_DATA);

	for (i = 0; i < flen; i++)
		dst[i] = fr[i];

	((f_life)(A_WLC_LIFETIME | 1u))(wlc, p, LIFETIME_MS);

	CNT[10]++;
	CNT[11] = (u32)((f_sendctl)(A_WLC_SENDCTL | 1u))(wlc, p, qi, scb, 0, 12, 0);
	((f_sendq)(A_WLC_SENDQ | 1u))(wlc, qi);
	return (int)CNT[11];
}

void inject_c(u32 wlc, u8 *arg, int len)
{
	int used = 0;

	CNT[0]++;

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




