#!/usr/bin/env python3
"""verify_pcap.py <capture.pcap> [SA]

Parses radiotap in a pcap, counts frames from SA (default 02:11:22:33:44:55),
and prints rate / channel / RSSI / timing. Needs only the Python stdlib.
"""
import struct
import sys
from collections import Counter


def frames(path, sa):
    data = open(path, "rb").read()
    off = 24
    out = []
    while off + 16 <= len(data):
        ts, tu, incl, orig = struct.unpack("<IIII", data[off:off + 16])
        off += 16
        pkt = data[off:off + incl]
        off += incl
        if len(pkt) < 8:
            continue
        pr = struct.unpack("<I", pkt[4:8])[0]
        it = pkt[2] | (pkt[3] << 8)
        if it < 8 or it + 16 > len(pkt):
            continue
        fr = pkt[it:]
        if fr[10:16] != sa:
            continue

        pos, fields = 8, {}
        for bit, size, align in ((0, 8, 8), (1, 1, 1), (2, 1, 1), (3, 4, 2),
                                 (4, 2, 2), (5, 1, 1), (6, 1, 1)):
            if not (pr >> bit) & 1:
                continue
            if align > 1:
                pos = (pos + align - 1) // align * align
            if pos + size > len(pkt):
                break
            fields[bit] = pkt[pos:pos + size]
            pos += size

        rate = fields.get(2, b"\x00")[0]
        ch = struct.unpack("<HH", fields[3])[0] if 3 in fields else None
        rssi = struct.unpack("<b", fields[5])[0] if 5 in fields else None
        out.append((ts + tu / 1e6, rate, ch, rssi, fr[0]))
    return out


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    path = sys.argv[1]
    sa = bytes.fromhex((sys.argv[2] if len(sys.argv) > 2
                        else "02:11:22:33:44:55").replace(":", ""))
    fr = frames(path, sa)
    print("frames from %s: %d" % (sa.hex(":"), len(fr)))
    if not fr:
        return
    dur = fr[-1][0] - fr[0][0]
    print("duration: %.1f s" % dur)
    print("rate:     %s" % Counter("%d (%.1f Mb/s)" % (r, r / 2.0) for _, r, _, _, _ in fr).most_common())
    print("channel:  %s" % Counter(c for _, _, c, _, _ in fr).most_common())
    rs = [x for _, _, _, x, _ in fr if x is not None]
    if rs:
        print("rssi:     min %d / max %d / avg %.1f dBm" % (min(rs), max(rs), sum(rs) / len(rs)))
    print("fc:       %s" % Counter("0x%02x" % f for *_, f in fr).most_common())
    gaps = sorted(fr[i + 1][0] - fr[i][0] for i in range(len(fr) - 1))
    if gaps:
        print("gap:      median %.3f s, max %.3f s" % (gaps[len(gaps) // 2], gaps[-1]))


if __name__ == "__main__":
    main()
