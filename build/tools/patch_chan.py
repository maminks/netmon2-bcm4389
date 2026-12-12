#!/usr/bin/env python3
"""final2 -> chan: добавить стаб канала и перехват вызова.

Сборка детерминированная, только stdlib.

  usage: patch_chan.py <fw_native_final2.bin> <out.bin>

Что делает:
  1) пишет 18-байтный стаб в свободный паддинг 0x320D80:
         push {r4,lr}            ; 10b5
         mov  r4,r0              ; 0446
         ldr  r3,[r4]            ; 2368   r0 = mi -> [mi] = mi->wlc
         ldrh r3,[r3,#0x23a]     ; b3f8 3a32  wlc->chanspec
         strh r3,[r4,#0x18]      ; 2383        mi->chanspec = wlc->chanspec
         bl   0x125BB4           ; 04f6 12ff  ROM wlc_monitor_phy_cal
         pop  {r4,pc}            ; 10bd
  2) меняет цель вызова в wlc_doiovar_patch (0x286888):
         было  bl 0x125BB4       ; 9ff6 94f9
         стало bl 0x320D80       ; 9af0 7afa
"""
import sys, hashlib

B = 0x200000
CODE_END = 0x320FF8

CH_STUB_ADDR = 0x320D80
CH_STUB = bytes.fromhex("10b504462368b3f83a32238304f612ff10bd")

BL_ADDR = 0x286888
BL_OLD = bytes.fromhex("9ff694f9")   # bl 0x125BB4
BL_NEW = bytes.fromhex("9af07afa")   # bl 0x320D80


def main(src, dst):
    d = bytearray(open(src, "rb").read())
    assert len(d) == 1764018, "unexpected input size %d" % len(d)

    area = d[CH_STUB_ADDR - B:CH_STUB_ADDR - B + len(CH_STUB)]
    assert area == b"\x00" * len(CH_STUB), "stub area is not free"
    assert CH_STUB_ADDR + len(CH_STUB) <= CODE_END

    cur = bytes(d[BL_ADDR - B:BL_ADDR - B + 4])
    assert cur == BL_OLD, "call site mismatch: " + cur.hex()

    d[CH_STUB_ADDR - B:CH_STUB_ADDR - B + len(CH_STUB)] = CH_STUB
    d[BL_ADDR - B:BL_ADDR - B + 4] = BL_NEW

    out = bytes(d)
    open(dst, "wb").write(out)
    print("chan: stub @%08x (%d B), bl @%08x" % (CH_STUB_ADDR, len(CH_STUB), BL_ADDR))
    print("sha256:", hashlib.sha256(out).hexdigest())


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2])
