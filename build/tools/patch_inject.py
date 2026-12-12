#!/usr/bin/env python3
"""chan + blob -> inject: хук wlc_doioctl_patch + стаб инъекции.

Сборка детерминированная, только stdlib.

  usage: patch_inject.py <fw_native_chan.bin> <inject_blob.bin> <out.bin>

Что делает:
  1) кладёт блоб (собранный arm-none-eabi-gcc из src/inject/*.c) в паддинг
     с адреса 0x320DA0 (линковка уже сделана на этот адрес);
  2) заменяет пролог wlc_doioctl_patch (0x284AE4, 4 байта) на
         b.w 0x320DA0             ; 9cf0 5cb9
     Стаб сам выполняет оригинальный push и для всех cmd != 408 уходит
     на 0x284AE8, поэтому поведение остальных ioctl не меняется.
"""
import sys, hashlib

B = 0x200000
CODE_END = 0x320FF8

HOOK_ADDR = 0x284AE4
HOOK_OLD = bytes.fromhex("2de9f047")   # push.w {r4,r5,r6,r7,r8,sb,sl,lr}
HOOK_NEW = bytes.fromhex("9cf05cb9")   # b.w 0x320DA0

STUB_ADDR = 0x320DA0


def main(src, blob_path, dst):
    d = bytearray(open(src, "rb").read())
    blob = open(blob_path, "rb").read()
    assert len(d) == 1764018, "unexpected input size %d" % len(d)
    assert 0 < len(blob) <= (CODE_END - STUB_ADDR), "blob too big: %d" % len(blob)

    assert bytes(d[HOOK_ADDR - B:HOOK_ADDR - B + 4]) == HOOK_OLD, "hook site mismatch"
    area = d[STUB_ADDR - B:STUB_ADDR - B + len(blob)]
    assert area == b"\x00" * len(blob), "stub area is not free"

    d[STUB_ADDR - B:STUB_ADDR - B + len(blob)] = blob
    d[HOOK_ADDR - B:HOOK_ADDR - B + 4] = HOOK_NEW

    out = bytes(d)
    open(dst, "wb").write(out)
    print("inject: blob %d B @%08x, hook @%08x" % (len(blob), STUB_ADDR, HOOK_ADDR))
    print("sha256:", hashlib.sha256(out).hexdigest())


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2], sys.argv[3])
