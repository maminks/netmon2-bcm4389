/* inject_hook.c — NEX_INJECT_FRAME (408) для BCM4389c1 fw 20.101.91.
 * RELEASE-сборка: без счётчиков и диагностики.
 *
 * Хук: 0x284AE4 (wlc_doioctl_patch). Трамплин повторяет оригинальный пролог
 * (push {r4,r5,r6,r7,r8,sb,sl,lr}), при cmd==408 зовёт inject_c и возвращает 0,
 * иначе уходит на 0x284AE8 (тело диспетчера).
 *
 * Кадр: TLV {u16 len; u16 type; frame[]}, len включает 4 байта заголовка.
 * Отправка — штатный wlc_sendctl() прошивки, rate 6 Мбит/с (rspec=12),
 * затем wlc_send_q(), чтобы очередь обслужилась сразу.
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
#define RATE_6M         12

#define WLC_MONITOR     0x120
#define WLC_OSH         0x04
#define WLC_BAND        0x24
#define WLC_ACT_QUEUE   0x31c
#define BAND_HWRS_SCB   0x10
#define SCB_BSSFCFG     0x0c

#define SKB_OFFSETS     0x04
#define SKB_DATA        0x08
#define SKB_LEN         0x0c

typedef void *(*f_pktget)(void *osh, u32 len);
typedef void  (*f_life)(u32 wlc, void *p, u32 life);
typedef int   (*f_sendctl)(u32 wlc, void *p, void *qi, void *scb,
                           u32 fifo, u32 rspec, int enq_only);
typedef void  (*f_sendq)(u32 wlc, void *qi);
typedef void *(*f_other)(u32 wlc);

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

/* RSDB: монитор мог быть включён на другом wlc */
static u32 pick_wlc(u32 wlc)
{
	if (*(u32 *)(wlc + WLC_MONITOR))
		return wlc;

	{
		void *o = ((f_other)(A_OTHER_WLC | 1u))(wlc);
		if (o && *(u32 *)((u32)o + WLC_MONITOR))
			return (u32)o;
	}
	return 0;
}

static int inject_one(u32 wlc0, const u8 *fr, int flen)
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

	osh = *(u32 *)(wlc + WLC_OSH);
	band = *(void **)(wlc + WLC_BAND);
	if (!osh || !band)
		return -1;

	scb = *(void **)((u8 *)band + BAND_HWRS_SCB);
	qi = *(void **)(wlc + WLC_ACT_QUEUE);
	if (!scb || !qi)
		return -1;
	if (!*(u32 *)((u8 *)scb + SCB_BSSFCFG))
		return -1;

	p = ((f_pktget)(A_HND_PKT_GET | 1u))((void *)osh, (u32)(flen + TXOFF));
	if (!p)
		return -1;

	/* pkttag (0x20..0x3b) и flags (0x10): hnd_pkt_get их не чистит,
	 * а wlc_sendctl читает bsscfg-индекс в pkt+0x25 */
	for (i = 0; i < 0x2c; i++)
		((volatile u8 *)p)[0x10 + i] = 0;

	*(u8 **)(p + SKB_DATA) += TXOFF;
	*(u32 *)(p + SKB_OFFSETS) += TXOFF;
	*(u16 *)(p + SKB_LEN) = (u16)flen;
	dst = *(volatile u8 **)(p + SKB_DATA);

	for (i = 0; i < flen; i++)
		dst[i] = fr[i];

	((f_life)(A_WLC_LIFETIME | 1u))(wlc, p, LIFETIME_MS);

	i = ((f_sendctl)(A_WLC_SENDCTL | 1u))(wlc, p, qi, scb, 0, RATE_6M, 0);
	((f_sendq)(A_WLC_SENDQ | 1u))(wlc, qi);

	return i ? 0 : -1;
}

void inject_c(u32 wlc, u8 *arg, int len)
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
