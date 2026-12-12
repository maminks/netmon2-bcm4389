/* nhtool - helper for patched BCM4389 firmware
 *   nhtool <iface> read <addr_hex> <len>
 *   nhtool <iface> inject <frame.bin>
 *   nhtool <iface> dump <addr_hex> <len> <out.bin>
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <net/if.h>

/* mon_cnt block address for the currently flashed firmware (E2+) */
static uint32_t g_mon_cnt;

struct dhd_ioctl {
    uint32_t cmd;
    void    *buf;
    uint32_t len;
    uint32_t set;
    uint32_t used;
    uint32_t needed;
    uint32_t driver;
};

static int send_ioc(const char *ifn, uint32_t cmd, void *buf, uint32_t len)
{
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) { perror("socket"); return -1; }
    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    strncpy(ifr.ifr_name, ifn, IFNAMSIZ - 1);
    struct dhd_ioctl ioc;
    memset(&ioc, 0, sizeof(ioc));
    ioc.cmd = cmd;
    ioc.buf = buf;
    ioc.len = len;
    ioc.set = 1;
    ioc.driver = 2;
    ifr.ifr_data = (void *)&ioc;
    int r = ioctl(s, SIOCDEVPRIVATE, &ifr);
    int e = errno;
    close(s);
    if (r < 0) { errno = e; return -1; }
    return r;
}

static int do_read(const char *ifn, uint32_t addr, unsigned len, unsigned char *out)
{
    unsigned char *buf = calloc(1, 8 + len);
    if (!buf) return -1;
    memcpy(buf, &addr, 4);
    memcpy(buf + 4, &len, 4);
    if (send_ioc(ifn, 429, buf, 8 + len) < 0) { free(buf); return -1; }
    unsigned got;
    memcpy(&got, buf + 4, 4);
    if (got > len) got = len;
    memcpy(out, buf + 8, got);
    free(buf);
    return (int)got;
}

/* mon_cnt lives at different addresses depending on patch build.
 * Pick the candidate whose first word looks like a firmware RAM pointer. */
static uint32_t find_mon_cnt(const char *ifn)
{
    static const uint32_t cands[] = { 0x39D29C, 0x39D2C0, 0x39D2C4, 0x39D2E4, 0x39D2F0, 0x39D2F4, 0x39D300, 0x39D304, 0x39D33C, 0x39D378, 0x39D394, 0x39D39C, 0x39D3A4, 0x39D3B4, 0x39D3BC, 0x39D3C8, 0x39D3D0, 0x39D3E0, 0x39D3E8, 0x39D3F0, 0x39D3F8, 0x39D400, 0x39D408 };
    unsigned char t[4];
    for (unsigned i = 0; i < sizeof(cands) / sizeof(cands[0]); i++) {
        if (do_read(ifn, cands[i], 4, t) != 4) continue;
        uint32_t v; memcpy(&v, t, 4);
        if (v >= 0x200000 && v < 0x4A0000) return cands[i];
    }
    return 0;
}

/* ---- injection helpers (aireplay-ng compatibility) ---- */

static uint32_t rd32(const unsigned char *p, int swap)
{
    uint32_t v;
    memcpy(&v, p, 4);
    if (swap) v = (v >> 24) | ((v >> 8) & 0xff00) | ((v << 8) & 0xff0000) | (v << 24);
    return v;
}

static uint16_t rd16(const unsigned char *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

#ifndef ENOTSUPP
#define ENOTSUPP 524
#endif

static int inject_frame(const char *ifn, const unsigned char *fr, unsigned len)
{
    if (len < 24 || len > 1600) return -1;
    unsigned char *buf = calloc(1, 4 + len);
    if (!buf) return -1;
    uint16_t tl = (uint16_t)(4 + len), ty = 0;
    memcpy(buf, &tl, 2);
    memcpy(buf + 2, &ty, 2);
    memcpy(buf + 4, fr, len);
    int r = -1;
    /* The radio can be momentarily busy right after another tool (airmon /
     * airodump) touched it; ENOTSUPP there is transient, not a real error. */
    for (int attempt = 0; attempt < 15; attempt++) {
        r = send_ioc(ifn, 408, buf, tl);
        if (r >= 0) break;
        if (errno != ENOTSUPP && errno != EAGAIN && errno != ENODEV) break;
        usleep(150000);
    }
    free(buf);
    return r;
}

static int parse_mac(const char *s, unsigned char out[6])
{
    unsigned a[6];
    if (!s) return -1;
    if (sscanf(s, "%x:%x:%x:%x:%x:%x", &a[0], &a[1], &a[2], &a[3], &a[4], &a[5]) != 6) return -1;
    for (int i = 0; i < 6; i++) out[i] = (unsigned char)a[i];
    return 0;
}

static int get_if_mac(const char *ifn, unsigned char mac[6])
{
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    struct ifreq ifr;
    if (s < 0) return -1;
    memset(&ifr, 0, sizeof(ifr));
    strncpy(ifr.ifr_name, ifn, IFNAMSIZ - 1);
    if (ioctl(s, SIOCGIFHWADDR, &ifr) != 0) { close(s); return -1; }
    memcpy(mac, ifr.ifr_hwaddr.sa_data, 6);
    close(s);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr,
            "usage:\n"
            "  %s iface read <addr_hex> <len>\n"
            "  %s iface dump <addr_hex> <len> <out.bin>\n"
            "  %s iface cnt | state [wlc_hex] | scb | 6g\n"
            "  %s iface chan <channel> | chan2 <chanspec> | wlchan <ch> | wlcmd <cmd> <int>\n"
            "  %s iface iovar <name> <value>\n"
            "  %s iface inject <frame.bin> | inject-pcap <file.pcap> [count] [delay_ms]\n"
            "  %s iface deauth <bssid> [client|broadcast] [count]\n"
            "  %s iface auth <bssid> [client] [count]\n"
            "  %s iface probe [ssid] [count]\n"
            "  %s iface inject-test\n",
            argv[0], argv[0], argv[0], argv[0], argv[0], argv[0], argv[0], argv[0], argv[0], argv[0]);
        return 2;
    }
    const char *ifn = argv[1];

    if (!strcmp(argv[2], "read")) {
        if (argc < 5) return 2;
        uint32_t addr = (uint32_t)strtoul(argv[3], NULL, 16);
        unsigned len = (unsigned)strtoul(argv[4], NULL, 0);
        if (!len || len > 60000) return 2;
        unsigned char *buf = calloc(1, len);
        if (!buf) return 1;
        int got = do_read(ifn, addr, len, buf);
        if (got < 0) { perror("read"); return 1; }
        for (int i = 0; i < got; i++) printf("%02x", buf[i]);
        printf("\n");
        free(buf);
        return 0;
    }

    if (!strcmp(argv[2], "poke")) {
        if (argc < 5) return 2;
        uint32_t addr = (uint32_t)strtoul(argv[3], NULL, 16);
        uint32_t val = (uint32_t)strtoul(argv[4], NULL, 0);
        unsigned char buf[8];
        memset(buf, 0, sizeof(buf));
        memcpy(buf, &addr, 4);
        memcpy(buf + 4, &val, 4);
        if (send_ioc(ifn, 434, buf, sizeof(buf)) < 0) {
            perror("poke");
            return 1;
        }
        uint32_t old = 0;
        memcpy(&old, buf + 4, 4);
        printf("addr=%08x old=%u\n", addr, old);
        return 0;
    }

    if (!strcmp(argv[2], "setmon")) {
        if (argc < 4) return 2;
        uint32_t val = (uint32_t)strtoul(argv[3], NULL, 0);
        unsigned char buf[24];
        memset(buf, 0, sizeof(buf));
        memcpy(buf, &val, 4);
        if (send_ioc(ifn, 433, buf, sizeof(buf)) < 0) {
            perror("setmon");
            return 1;
        }
        uint32_t v[6];
        memcpy(v, buf, sizeof(v));
        printf("ret=%d (0x%08x) monitor=%u _mon=%u mon_info=%08x wlc_c=%08x\n",
               (int)v[1], v[1], v[2], v[3], v[4], v[5]);
        return 0;
    }

    if (!strcmp(argv[2], "regs")) {
        unsigned char buf[64];
        memset(buf, 0, sizeof(buf));
        if (send_ioc(ifn, 432, buf, sizeof(buf)) < 0) {
            perror("regs");
            return 1;
        }
        uint32_t v[16];
        memcpy(v, buf, sizeof(v));
        printf("ioctl_wlc=%08x mon=%u minfo=%08x set_calls=%u set_ok=%u iov_wlc=%08x\n",
               v[0], v[1], v[2], v[3], v[4], v[5]);
        printf("rx_wlc=%08x rx_mon=%u rx_minfo=%08x hook=%u send=%u skip_mon=%u skip_info=%u skip_dev=%u short=%u len=%u\n",
               v[6], v[7], v[8], v[9], v[10], v[11], v[12], v[13], v[14], v[15]);
        return 0;
    }

    if (!strcmp(argv[2], "callmon")) {
        if (argc < 5) return 2;
        uint32_t set = (uint32_t)strtoul(argv[3], NULL, 0);
        uint32_t val = (uint32_t)strtoul(argv[4], NULL, 0);
        unsigned char buf[16];
        memset(buf, 0, sizeof(buf));
        memcpy(buf, &set, 4);
        memcpy(buf + 4, &val, 4);
        if (send_ioc(ifn, 431, buf, sizeof(buf)) < 0) {
            perror("callmon");
            return 1;
        }
        uint32_t out = 0, r = 0, wlcp = 0;
        memcpy(&out, buf + 4, 4);
        memcpy(&r, buf + 8, 4);
        memcpy(&wlcp, buf + 12, 4);
        printf("ret=%d (0x%08x) out=0x%08x wlc=%08x\n", (int)r, r, out, wlcp);
        return 0;
    }

    if (!strcmp(argv[2], "cnt")) {
        if (!g_mon_cnt && !(g_mon_cnt = find_mon_cnt(ifn))) { fprintf(stderr, "mon_cnt not found\n"); return 1; }
        /* mon_cnt block, newest layout up to 0x40 bytes */
        unsigned char b[80];
        int got = do_read(ifn, g_mon_cnt, sizeof(b), b);
        if (got < 0) { perror("cnt"); return 1; }
        if (got < 0x28) { fprintf(stderr, "short counter block: %d\n", got); return 1; }
        uint32_t v[20];
        for (int i = 0; i < 20; i++) memcpy(&v[i], b + i * 4, 4);
        printf("wlc        = 0x%08x\n", v[0]);
        printf("hook_count = %u\n", v[1]);
        printf("rx_count   = %u\n", v[2]);
        printf("rx_fail    = %u\n", v[3]);
        printf("tx_count   = %u\n", v[4]);
        printf("tx_fail    = %u\n", v[5]);
        printf("tx_last_ret= 0x%08x (%d)\n", v[6], (int32_t)v[6]);
        printf("ch_last    = 0x%08x\n", v[7]);
        printf("ch_ret     = 0x%08x (%d)\n", v[8], (int32_t)v[8]);
        printf("ch_err     = %u\n", v[9]);
        if (got >= 0x38) {
            printf("rx_no_mon  = %u\n", v[10]);
            printf("rx_no_minfo= %u\n", v[11]);
            printf("rx_no_xmit = %u\n", v[12]);
            printf("rx_short   = %u\n", v[13]);
        }
        if (got >= 0x44) printf("ch_ret2    = 0x%08x (%d)\n", v[16], (int32_t)v[16]);
        if (got >= 0x48) printf("rx_wlc     = 0x%08x\n", v[17]);
        return 0;
    }

    if (!strcmp(argv[2], "state")) {
        /* read the interesting wlc fields from mon_cnt.wlc */
        unsigned char b[8];
        if (!g_mon_cnt && !(g_mon_cnt = find_mon_cnt(ifn))) { fprintf(stderr, "mon_cnt not found\n"); return 1; }
        int got = do_read(ifn, g_mon_cnt, 4, b);
        if (got < 4) { perror("state"); return 1; }
        uint32_t wlc; memcpy(&wlc, b, 4);
        if (!wlc) { fprintf(stderr, "mon_cnt.wlc == 0\n"); return 1; }
        if (argc >= 4) wlc = (uint32_t)strtoul(argv[3], NULL, 16);
        struct { const char *n; uint32_t off; int bytes; } f[] = {
            { "pub        ", 0x000, 4 },
            { "monitor    ", 0x120, 4 },
            { "band       ", 0x024, 4 },
            { "chanspec   ", 0x23a, 2 },
            { "active_queue", 0x31c, 4 },
            { "mon_info   ", 0x41c, 4 },
            { "hw/a0      ", 0x0a0, 4 },
            { "c0         ", 0x0c0, 4 },
        };
        printf("wlc = 0x%08x\n", wlc);
        for (unsigned i = 0; i < sizeof(f) / sizeof(f[0]); i++) {
            unsigned char t[8] = {0};
            int g = do_read(ifn, wlc + f[i].off, f[i].bytes, t);
            if (g <= 0) { printf("%s = <read failed %d>\n", f[i].n, g); continue; }
            uint32_t x = 0; memcpy(&x, t, f[i].bytes);
            printf("%s = 0x%0*x\n", f[i].n, f[i].bytes * 2, x);
        }
        /* guard fields from wlc->pub (wlc_doiovar chanspec path) */
        uint32_t pub = 0;
        unsigned char t[4];
        if (do_read(ifn, wlc, 4, t) == 4) memcpy(&pub, t, 4);
        if (pub) {
            uint32_t v = 0;
            if (do_read(ifn, pub + 0x1c, 4, t) == 4) { memcpy(&v, t, 4); printf("pub+0x1c   = 0x%08x\n", v); }
            if (do_read(ifn, pub + 0x3a, 1, t) == 1) { printf("pub+0x3a   = 0x%02x\n", t[0]); }
            if (do_read(ifn, pub + 0x00, 4, t) == 4) { memcpy(&v, t, 4); printf("pub+0x00   = 0x%08x\n", v); }
        }
        return 0;
    }

    if (!strcmp(argv[2], "deauth")) {
        unsigned char bssid[6], client[6];
        int bcast = 1, count = 1, sent = 0;
        unsigned char fr[32];
        if (argc < 4 || parse_mac(argv[3], bssid)) {
            fprintf(stderr, "usage: %s iface deauth <bssid> [client|broadcast] [count]\n", argv[0]);
            return 2;
        }
        if (argc >= 5 && parse_mac(argv[4], client) == 0) bcast = 0;
        if (argc >= 6) count = atoi(argv[5]);
        if (count < 0) count = 0;
        memset(fr, 0, sizeof(fr));
        fr[0] = 0xc0; fr[1] = 0x00;
        for (int i = 0; i < 6; i++) {
            fr[4 + i] = bcast ? 0xff : client[i];
            fr[10 + i] = bssid[i];
            fr[16 + i] = bssid[i];
        }
        fr[24] = 7; fr[25] = 0;   /* reason: class 3 frame from nonassociated STA */
        printf("deauth -> %s%s every 100ms%s\n",
               bcast ? "ff:ff:ff:ff:ff:ff" : argv[4],
               bcast ? " (broadcast)" : "", count ? "" : ", forever");
        fflush(stdout);
        for (int k = 0; count == 0 || k < count; k++) {
            if (inject_frame(ifn, fr, 26) < 0) { perror("deauth"); return 1; }
            sent++;
            usleep(100000);
        }
        printf("deauth sent: %d\n", sent);
        return 0;
    }

    if (!strcmp(argv[2], "auth")) {
        unsigned char bssid[6], client[6], mymac[6] = {0}, fr[32];
        int count = 1, sent = 0;
        if (argc < 4 || parse_mac(argv[3], bssid)) {
            fprintf(stderr, "usage: %s iface auth <bssid> [client] [count]\n", argv[0]);
            return 2;
        }
        if (get_if_mac(ifn, mymac) != 0) memset(mymac, 0x02, 6);
        if (argc < 5 || parse_mac(argv[4], client) != 0) memcpy(client, mymac, 6);
        if (argc >= 6) count = atoi(argv[5]);
        if (count < 0) count = 0;
        memset(fr, 0, sizeof(fr));
        fr[0] = 0xb0; fr[1] = 0x00;
        memcpy(fr + 4, bssid, 6);
        memcpy(fr + 10, client, 6);
        memcpy(fr + 16, bssid, 6);
        fr[24] = 0; fr[25] = 0;   /* open system */
        fr[26] = 1; fr[27] = 0;   /* auth seq 1 */
        fr[28] = 0; fr[29] = 0;   /* success */
        for (int k = 0; count == 0 || k < count; k++) {
            if (inject_frame(ifn, fr, 30) < 0) { perror("auth"); return 1; }
            sent++;
            usleep(100000);
        }
        printf("auth sent: %d\n", sent);
        return 0;
    }

    if (!strcmp(argv[2], "probe")) {
        unsigned char fr[128], mymac[6] = {0};
        const char *ssid = (argc >= 4) ? argv[3] : "";
        int count = 1, sent = 0;
        size_t sl = strlen(ssid);
        if (sl > 32) sl = 32;
        if (argc >= 5) count = atoi(argv[4]);
        if (count < 0) count = 0;
        if (get_if_mac(ifn, mymac) != 0) memset(mymac, 0x02, 6);
        memset(fr, 0, sizeof(fr));
        fr[0] = 0x40; fr[1] = 0x00;
        memset(fr + 4, 0xff, 6);
        memcpy(fr + 10, mymac, 6);
        memset(fr + 16, 0xff, 6);
        unsigned p = 24;
        fr[p++] = 0x00; fr[p++] = (unsigned char)sl;
        memcpy(fr + p, ssid, sl);
        p += (unsigned)sl;
        fr[p++] = 0x01; fr[p++] = 0x04; fr[p++] = 0x82; fr[p++] = 0x84; fr[p++] = 0x8b; fr[p++] = 0x96;
        for (int k = 0; count == 0 || k < count; k++) {
            if (inject_frame(ifn, fr, p) < 0) { perror("probe"); return 1; }
            sent++;
            usleep(100000);
        }
        printf("probe \"%s\" sent: %d\n", ssid, sent);
        return 0;
    }

    if (!strcmp(argv[2], "inject-test")) {
        unsigned char fr[64], mymac[6] = {0};
        if (get_if_mac(ifn, mymac) != 0) memset(mymac, 0x02, 6);
        memset(fr, 0, sizeof(fr));
        fr[0] = 0x40; fr[1] = 0x00;
        memset(fr + 4, 0xff, 6);
        memcpy(fr + 10, mymac, 6);
        memset(fr + 16, 0xff, 6);
        fr[24] = 0x00; fr[25] = 0x00;
        fr[26] = 0x01; fr[27] = 0x04; fr[28] = 0x82; fr[29] = 0x84; fr[30] = 0x8b; fr[31] = 0x96;
        for (int k = 0; k < 3; k++) {
            if (inject_frame(ifn, fr, 32) < 0) { perror("inject-test"); return 1; }
            usleep(200000);
        }
        printf("probe injected x3 (iface %s, sa=%02x:%02x:%02x:%02x:%02x:%02x)\n",
               ifn, mymac[0], mymac[1], mymac[2], mymac[3], mymac[4], mymac[5]);
        return 0;
    }

    if (!strcmp(argv[2], "inject-pcap")) {
        if (argc < 4) { fprintf(stderr, "usage: %s iface inject-pcap <file.pcap> [count] [delay_ms]\n", argv[0]); return 2; }
        int count = 1, delay_ms = 20, sent = 0;
        if (argc >= 5) count = atoi(argv[4]);
        if (argc >= 6) delay_ms = atoi(argv[5]);
        if (count < 0) count = 0;
        if (delay_ms < 0) delay_ms = 0;
        FILE *f = fopen(argv[3], "rb");
        if (!f) { perror("open pcap"); return 1; }
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (sz < 24) { fprintf(stderr, "pcap too short\n"); fclose(f); return 1; }
        unsigned char *d = malloc((size_t)sz);
        if (!d) { fclose(f); return 1; }
        if (fread(d, 1, (size_t)sz, f) != (size_t)sz) { perror("read pcap"); free(d); fclose(f); return 1; }
        fclose(f);
        int swap = 0;
        uint32_t magic = rd32(d, 0);
        if (magic == 0xa1b2c3d4u || magic == 0xa1b23c4du) swap = 0;
        else if (magic == 0xd4c3b2a1u || magic == 0x4d3cb2a1u) swap = 1;
        else { fprintf(stderr, "bad pcap magic 0x%08x\n", magic); free(d); return 1; }
        uint32_t lt = rd32(d + 20, swap);
        long p = 24;
        int frames_in_file = 0;
        while (p + 16 <= sz) {
            uint32_t incl = rd32(d + p + 8, swap);
            long dp = p + 16;
            if (!incl || dp + (long)incl > sz) break;
            const unsigned char *data = d + dp;
            const unsigned char *fr = data;
            unsigned flen = incl;
            if (lt == 127) {                       /* radiotap */
                if (incl < 5) { p = dp + incl; continue; }
                unsigned itlen = rd16(data + 2);
                if (itlen < 4 || itlen >= incl) { p = dp + incl; continue; }
                fr = data + itlen;
                flen = incl - itlen;
            } else if (lt != 105) {                /* not plain 802.11 */
                fprintf(stderr, "unsupported pcap linktype %u (need 105/127)\n", lt);
                free(d);
                return 1;
            }
            frames_in_file++;
            for (int k = 0; count == 0 || k < count; k++) {
                if (inject_frame(ifn, fr, flen) < 0) { perror("inject-pcap"); free(d); return 1; }
                sent++;
                if (delay_ms) usleep((useconds_t)delay_ms * 1000);
            }
            p = dp + incl;
        }
        free(d);
        printf("inject-pcap: %d frame(s) in file, %d send(s), lt=%u\n", frames_in_file, sent, lt);
        return (sent > 0) ? 0 : 1;
    }

    if (!strcmp(argv[2], "inject")) {
        if (argc < 4) return 2;
        FILE *f = fopen(argv[3], "rb");
        if (!f) { perror("open frame"); return 1; }
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (sz <= 0 || sz > 60000) { fprintf(stderr, "bad frame size %ld\n", sz); return 1; }
        unsigned char *buf = calloc(1, 4 + sz);
        if (!buf) return 1;
        uint16_t tl = (uint16_t)(4 + sz), ty = 0;
        memcpy(buf, &tl, 2);
        memcpy(buf + 2, &ty, 2);
        if (fread(buf + 4, 1, (size_t)sz, f) != (size_t)sz) { perror("read"); return 1; }
        fclose(f);
        int r = send_ioc(ifn, 408, buf, tl);
        free(buf);
        if (r < 0) { perror("inject"); return 1; }
        printf("inject sent (%ld bytes)\n", sz);
        return 0;
    }

    if (!strcmp(argv[2], "dump")) {
        if (argc < 6) return 2;
        uint32_t addr = (uint32_t)strtoul(argv[3], NULL, 16);
        unsigned long len = strtoul(argv[4], NULL, 0);
        const char *out = argv[5];
        FILE *f = fopen(out, "wb");
        if (!f) { perror("open out"); return 1; }
        unsigned char *buf = malloc(4096);
        if (!buf) return 1;
        unsigned long done = 0;
        while (done < len) {
            unsigned chunk = (len - done > 4096) ? 4096 : (unsigned)(len - done);
            int got = do_read(ifn, addr + (uint32_t)done, chunk, buf);
            if (got <= 0) { fprintf(stderr, "read failed at 0x%lx got=%d\n", (unsigned long)(addr + done), got); break; }
            fwrite(buf, 1, got, f);
            done += got;
        }
        fclose(f);
        printf("dumped %lu bytes to %s\n", done, out);
        free(buf);
        return (done == len) ? 0 : 1;
    }

    if (!strcmp(argv[2], "6g")) {
        unsigned char b[4];
        if (!g_mon_cnt && !(g_mon_cnt = find_mon_cnt(ifn))) { fprintf(stderr, "mon_cnt not found\n"); return 1; }
        uint32_t wlc, hw, p, q, v;
        if (do_read(ifn, g_mon_cnt, 4, b) != 4) { perror("6g"); return 1; }
        memcpy(&wlc, b, 4);
        if (!wlc) { fprintf(stderr, "wlc==0\n"); return 1; }
        if (do_read(ifn, wlc + 0x18, 4, b) != 4) { perror("hw"); return 1; }
        memcpy(&hw, b, 4);
        printf("wlc=0x%08x hw=0x%08x\n", wlc, hw);
        if (hw && do_read(ifn, hw + 0x18, 4, b) == 4) {
            memcpy(&p, b, 4);
            printf("hw+0x18=0x%08x\n", p);
            if (p && do_read(ifn, p + 0x294, 1, b) == 1) printf("byte[p+0x294]=0x%02x\n", b[0]);
        }
        if (hw && do_read(ifn, hw + 0x68c, 4, b) == 4) {
            memcpy(&q, b, 4);
            printf("hw+0x68c=0x%08x\n", q);
            if (q && do_read(ifn, q + 4, 4, b) == 4) { memcpy(&v, b, 4); printf("dword[q+4]=%u (0x%x)\n", v, v); }
        }
        return 0;
    }

    if (!strcmp(argv[2], "scb")) {
        unsigned char b[8];
        if (!g_mon_cnt && !(g_mon_cnt = find_mon_cnt(ifn))) { fprintf(stderr, "mon_cnt not found\n"); return 1; }
        if (do_read(ifn, g_mon_cnt, 4, b) != 4) { perror("scb"); return 1; }
        uint32_t wlc; memcpy(&wlc, b, 4);
        if (!wlc) { fprintf(stderr, "wlc==0 (make any ioctl first)\n"); return 1; }
        uint32_t band = 0, scb = 0;
        if (do_read(ifn, wlc + 0x24, 4, b) == 4) memcpy(&band, b, 4);
        printf("wlc=0x%08x band=0x%08x\n", wlc, band);
        if (band && do_read(ifn, band + 0x10, 4, b) == 4) memcpy(&scb, b, 4);
        printf("hwrs_scb=0x%08x\n", scb);
        if (scb) {
            const uint32_t offs[] = { 0x0c, 0x1c, 0x23, 0x90, 0x94, 0x98 };
            for (unsigned i = 0; i < sizeof(offs)/sizeof(offs[0]); i++) {
                uint32_t v = 0;
                if (do_read(ifn, scb + offs[i], 4, b) == 4) memcpy(&v, b, 4);
                printf("scb+0x%02x = 0x%08x\n", offs[i], v);
            }
        }
        return 0;
    }

    if (!strcmp(argv[2], "wlcmd")) {
        if (argc < 5) { fprintf(stderr, "usage: %s iface wlcmd <cmd> <int>\n", argv[0]); return 2; }
        uint32_t cmd = (uint32_t)strtoul(argv[3], NULL, 0);
        uint32_t val = (uint32_t)strtoul(argv[4], NULL, 0);
        int r = send_ioc(ifn, cmd, &val, 4);
        if (r < 0) { perror("wlcmd"); return 1; }
        printf("wlcmd %u=%u sent\n", cmd, val);
        return 0;
    }

    if (!strcmp(argv[2], "wlchan")) {
        if (argc < 4) return 2;
        uint32_t ch = (uint32_t)strtoul(argv[3], NULL, 0);
        int r = send_ioc(ifn, 30, &ch, 4);
        if (r < 0) { perror("wlchan"); return 1; }
        printf("wlchan %u sent\n", ch);
        return 0;
    }

    if (!strcmp(argv[2], "iovar")) {
        if (argc < 5) { fprintf(stderr, "usage: %s iface iovar <name> <int>\n", argv[0]); return 2; }
        const char *name = argv[3];
        uint32_t val = (uint32_t)strtoul(argv[4], NULL, 0);
        size_t nl = strlen(name) + 1;
        unsigned len = (unsigned)(nl + 4);
        unsigned char *buf = calloc(1, len + 4);
        if (!buf) return 1;
        memcpy(buf, name, nl);
        memcpy(buf + nl, &val, 4);
        int r = send_ioc(ifn, 263, buf, len);   /* WLC_SET_VAR */
        int e = errno;
        free(buf);
        if (r < 0) { errno = e; perror("iovar"); return 1; }
        printf("iovar %s=%u sent\n", name, val);
        return 0;
    }

    if (!strcmp(argv[2], "chan2")) {
        if (argc < 4) return 2;
        uint32_t cs = (uint32_t)strtoul(argv[3], NULL, 0);
        int r = send_ioc(ifn, 431, &cs, 4);
        if (r < 0) { perror("chan2"); return 1; }
        printf("chan2 0x%x sent\n", cs);
        return 0;
    }

    if (!strcmp(argv[2], "chan")) {
        if (argc < 4) return 2;
        uint32_t ch = (uint32_t)strtoul(argv[3], NULL, 0);
        int r = send_ioc(ifn, 430, &ch, 4);
        if (r < 0) { perror("chan"); return 1; }
        printf("chan %u sent\n", ch);
        return 0;
    }

    fprintf(stderr, "unknown mode %s\n", argv[2]);
    return 2;
}
