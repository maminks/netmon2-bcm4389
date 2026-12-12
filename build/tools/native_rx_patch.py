#!/usr/bin/env python3
"""
native_rx_patch.py - relocate the BCM4389c1 monitor-RX code from the 20.101.43
monitor2 build (fw_bcmdhd_monitor.bin) into our 20.101.91 build.

Static only: reads a firmware file, writes a patched one. Never touches a device.

    python native_rx_patch.py --base C:\\Temp\\opencode\\fw_final.bin --out fw_native_rx.bin

Facts used (see REPORT.md):
  * monitor image: C:\\Temp\\opencode\\roma_agent_e\\fw_bcmdhd_monitor.bin (20.101.43 c1 monitor2)
  * base image:    any 20.101.91 c1 image (default fw_final.bin, 1764018 bytes)
  * RAM base 0x200000; file offset == addr-0x200000 inside the RAM window.
"""
import argparse
import re
import struct
import sys

BASE = 0x200000
MON = r'<workdir>\roma_agent_e\fw_bcmdhd_monitor.bin'
DEFAULT_BASE = r'<workdir>\fw_final.bin'

# name, start, block end (incl. pc-literal pool), code end, extra entry points
# (extra entries = the TBB case bodies of wlc_recv_mon_compute_rspec, whose
#  table encodes halfword offsets: target = table_base + 2*byte).
BLOCKS = [
    ('wlc_bmac_recv_monitor', 0x2fe20c, 0x2fe2b8, 0x2fe2b4, ()),
    ('wlc_recv_mon_rspec_helper_a', 0x29f1ac, 0x29f2bc, 0x29f2b0, ()),
    ('wlc_monitor_fp_ramcopy', 0x2cabfc, 0x2cae68, 0x2cae5c, ()),
    ('wlc_recv_mon_compute_rspec', 0x2f5770, 0x2f57f0, 0x2f57e6,
     (0x2f5786, 0x2f5794, 0x2f57a4, 0x2f57da, 0x2f57de)),
    ('wl_sendup_monitor', 0x281240, 0x28126c, 0x281268, ()),
    ('wlc_monitor_rxsts_sub', 0x2fe14e, 0x2fe20c, 0x2fe20a, ()),
    ('wlc_monitor_hw_getter', 0x2fe138, 0x2fe14e, 0x2fe14e, ()),
    ('wlc_monitor_ampdu_drain', 0x2ca8b4, 0x2ca9cc, 0x2ca9c0, ()),
]

# monitor address -> address in 20.101.91. Verified by unique 64-byte block match
# or (where code differs slightly) by map name + structural comparison (REPORT.md b).
REMAP = {
    0x2f65c4: 0x2f5358,   # dma_rx
    0x2fde24: 0x2fcbc0,   # wlc_bmac_dma_rxfill
    0x276de0: 0x2761cc,   # osl_obfuscate_ptr
    0x216658: 0x215bb8,   # hnd_pkt_free
    0x211d4c: 0x211dd6,   # rte_bzero
    0x2125c6: 0x212376,   # memcpy
    0x2f93d4: 0x2f8170,   # phy_rssi_compute_rssi_api
    0x2f54a8: 0x2f42d8,   # pktlast
    0x2f5480: 0x2f42b0,   # fatal_logbuf_start
    0x29edfc: 0x29cef4,   # wlc_bmac_read_shm
    0x2f5998: 0x2f4748,   # wf_vht_plcp_to_rspec
    0x2f5946: 0x2f46f6,   # wf_he_plcp_to_rspec
    0x2f5bcc: 0x2f4960,   # lb_free (packet release path)
}
# ROM targets are absolute and identical in our ROM blob:
ROM_OK = {0x12398, 0x12478, 0x8aec0, 0x84d04, 0x88df8, 0xe450, 0xe227c}

SLOTS = {
    0x20f854: 0x2f5770,   # __ramfnptr_bcmwifi_monitor$wlc_recv_mon_compute_rspec
    0x20fb9c: 0x2fe20c,   # __ramfnptr_wlc_bmac_recv_monitor
    0x2102b8: 0x281240,   # __ramfnptr_wl_sendup_monitor
}
HND_UNIMPL = 0x273de1

# Lazy bootstrap of wlc->monitor_info (the bcmwifi_monitor context, wlc+0x5f4).
# 20.101.43 monitor2 does this at attach time (0x352056..0x35207e):
#   addw r0,r4,#0x5f4 ; bl bcmwifi_monitor_create  (0xE484)
#   bl wlc_corerev_get (0xA2D20) -> bcmwifi_set_corerev_major (0xE4CC)
#   bl wlc_corerev_minor_get (0xA2D28) -> bcmwifi_set_corerev_minor (0xE4D4)
# 20.101.91 never creates it, and bcmwifi_monitor() returns 0 for a NULL ctx,
# which makes wlc_monitor_fp drop every frame.  The slot therefore goes to a
# wrapper that creates it once, in RX context, then tail-calls the real function.
WRAP_SRC = """
    push {r0, r1, r2, r3, r4, lr}
    ldr  r0, [r0, #8]
    ldr  r1, [r0, #0x5f4]
    cbnz r1, wrap_ok
    bl   #@ENSURE@
wrap_ok:
    pop  {r0, r1, r2, r3, r4, lr}
    b.w  #@RECV@
"""

ENSURE_SRC = """
    ldr  r1, [r0, #0x5f4]
    cbnz r1, skip
    push {r4, r5, r6, lr}
    mov  r4, r0
    addw r0, r4, #0x5f4
    bl   #0xe484
    ldr  r5, [r4, #0x5f4]
    cbz  r5, out
    mov  r0, r4
    bl   #0xa2d20
    sxtb r1, r0
    mov  r0, r5
    bl   #0xe4cc
    ldr  r5, [r4, #0x5f4]
    mov  r0, r4
    bl   #0xa2d28
    sxtb r1, r0
    mov  r0, r5
    bl   #0xe4d4
out:
    pop  {r4, r5, r6, pc}
skip:
    bx   lr
"""


ENTRY_SRC = """
    push {r0, r1, r2, r3, r4, lr}
    mov  r4, r0
    cmp  r1, #0
    beq  entry_done
    bl   #@ENSURE_MON@
    ldr  r2, [r4, #0x5f4]
    cbnz r2, entry_done
    mov  r0, r4
    bl   #@ENSURE_MI@
entry_done:
    pop  {r0, r1, r2, r3, r4, lr}
    push {r3, r4, r5, lr}
    mov  r4, r0
    b.w  #0x284ca4
"""

ENSURE_MON_SRC = """
    cbz  r0, em_ret0
    push {r4, r5, r6, lr}
    mov  r4, r0
    ldr  r3, [r0]
    cbz  r3, em_1
    ldrb.w r2, [r3, #0x129]
    cbnz r2, em_1
    movs r2, #2
    strb.w r2, [r3, #0x129]
em_1:
    ldr.w r5, [r4, #0x41c]
    cbnz r5, em_out
    movs r0, #0x20
    bl   #0x8ae18
    mov  r5, r0
    cbz  r0, em_out
    movs r0, #0x20
    bl   #0x8ae18
    str  r0, [r5, #8]
    movs r0, #0xc
    bl   #0x8ae18
    str  r0, [r5, #0x1c]
    ldr  r3, [r5, #8]
    cbz  r0, em_fail
    cbz  r3, em_fail
    str  r4, [r5]
    ldrh.w r3, [r4, #0x23a]
    strh r3, [r5, #0x18]
    str.w r5, [r4, #0x41c]
em_out:
    mov  r0, r5
    pop  {r4, r5, r6, pc}
em_fail:
    movs r0, #0
    pop  {r4, r5, r6, pc}
em_ret0:
    movs r0, #0
    bx   lr
"""

# actual first instruction pair of wlc_set_monitor in 20.101.91 (0x284CA0)
STOCK_SETMON = bytes.fromhex('38b50446')


def assemble(ks, src, addr, **subs):
    for k, v in subs.items():
        src = src.replace('@%s@' % k, hex(v))
    enc, _ = ks.asm(src, addr=addr)
    return bytes(enc)



# ------------------------------------------------------------------ encoders
def u32(d, a):
    return struct.unpack_from('<I', d, a - BASE)[0]


def _bl_like(addr, target, h2_base):
    off = target - (addr + 4)
    if off & 1:
        raise ValueError('odd branch offset %x at %08x' % (off, addr))
    if not (-(1 << 24) <= off < (1 << 24)):
        raise ValueError('branch out of range at %08x' % addr)
    s = 1 if off < 0 else 0
    off &= (1 << 25) - 1
    i1 = (off >> 23) & 1
    i2 = (off >> 22) & 1
    imm10 = (off >> 12) & 0x3FF
    imm11 = (off >> 1) & 0x7FF
    j1 = (i1 ^ s) ^ 1
    j2 = (i2 ^ s) ^ 1
    return struct.pack('<HH', 0xF000 | (s << 10) | imm10,
                       h2_base | (j1 << 13) | (j2 << 11) | imm11)


def bl_encode(addr, target):
    return _bl_like(addr, target, 0xD000)


def bw_encode(addr, target):
    return _bl_like(addr, target, 0x9000)


def ldrlit_encode(addr, rt, target):
    """LDR.W Rt,[PC,#imm12]  ==  F8DF | Rt:imm12"""
    pc = (addr + 4) & ~3
    imm = target - pc
    if not (0 <= imm < 4096):
        raise ValueError('ldr literal out of range: %x' % imm)
    return struct.pack('<HH', 0xF8DF, (rt << 12) | imm)


def ins_target(ins):
    """immediate branch target of a Thumb instruction, or None"""
    m = re.search(r'#(0x[0-9a-fA-F]+)', ins.op_str)
    return int(m.group(1), 16) if m else None


# ------------------------------------------------------------------ image walk
def walk(md, img, start, code_end, extra=()):
    """CFG walk of a Thumb function inside the monitor image.

    Follows fall-through, conditional branches and b/b.w; follows nothing into
    calls.  Adds `extra` seeds (TBB case bodies).  Never decodes literal pools
    or the TBB table itself.
    """
    todo = [start] + list(extra)
    seen = {}
    while todo:
        a = todo.pop()
        if a in seen or not (start <= a < code_end):
            continue
        ins = next(md.disasm(img[a - BASE:a - BASE + 4], a), None)
        if ins is None:
            continue
        seen[a] = ins
        mn = ins.mnemonic
        tgt = ins_target(ins)
        if mn.startswith('pop') and 'pc' in ins.op_str:
            continue
        if mn == 'bx' or mn == 'blx':
            continue
        if mn in ('b', 'b.w'):
            if tgt is not None and start <= tgt < code_end:
                todo.append(tgt)
            continue
        if mn in ('tbb', 'tbh'):
            continue
        if (mn.startswith('b') or mn in ('cbz', 'cbnz')) and tgt is not None \
                and start <= tgt < code_end:
            todo.append(tgt)
        todo.append(a + ins.size)
    return [seen[k] for k in sorted(seen)]


def find_free_run(d, size, prefer=0x32051c):
    """Find a zeroed, 4-aligned run of `size` bytes inside the code window."""
    for start in ((prefer + 3) & ~3, prefer):
        if all(d[i - BASE] == 0 for i in range(start, start + size)):
            return start
    lo, hi = 0x220000, BASE + len(d) - size
    i = lo
    while i < hi:
        if d[i - BASE] == 0 and (i & 3) == 0:
            j = i
            while j < hi and d[j - BASE] == 0:
                j += 1
            if j - i >= size:
                return i
            i = j
        else:
            i += 1
    raise RuntimeError('no free zero run of %d bytes' % size)


def load_map_names(path):
    import re
    m = {}
    for line in open(path, errors='ignore'):
        mm = re.match(r'^([0-9a-fA-F]{8})\s+(\S)\s+(\S+)\s*$', line.rstrip())
        if mm:
            m.setdefault(int(mm.group(1), 16), mm.group(3))
    return m


# ------------------------------------------------------------------ main
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--base', default=DEFAULT_BASE)
    ap.add_argument('--mon', default=MON)
    ap.add_argument('--out', default='fw_native_rx.bin')
    ap.add_argument('--map', default=r'<workdir>\map\fw_bcmdhd.map')
    ap.add_argument('--report', default='reloc_report.md')
    ap.add_argument('--moninfo-guard', action='store_true',
                    help='redirect wlc->mon_info loads to a static mon_info inside the blob '
                         '(only needed if monitor RX can run without netmon2 ensure_mon)')
    ap.add_argument('--no-enable', action='store_true',
                    help='do not hook wlc_set_monitor (base already has a monitor-enable hook)')
    args = ap.parse_args()

    from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB, CS_MODE_LITTLE_ENDIAN
    md = Cs(CS_ARCH_ARM, CS_MODE_THUMB | CS_MODE_LITTLE_ENDIAN)

    d = bytearray(open(args.base, 'rb').read())
    mon = open(args.mon, 'rb').read()
    names = load_map_names(args.map)

    for slot in SLOTS:
        v = u32(d, slot)
        if v != HND_UNIMPL:
            print('!! slot %08x is %08x, expected hnd_unimpl %08x' % (slot, v, HND_UNIMPL))
            print('   refusing to patch (already patched?)')
            sys.exit(2)

    total = sum(b[2] - b[1] for b in BLOCKS)
    from keystone import Ks, KS_ARCH_ARM, KS_MODE_THUMB
    ks = Ks(KS_ARCH_ARM, KS_MODE_THUMB)

    def wrap_src(ensure, recv):
        return (WRAP_SRC.replace('@ENSURE@', hex(ensure))
                        .replace('@RECV@', hex(recv)))

    # sizes are address independent (all branches are 2/4 bytes wide)
    prov = 0x320000
    sizes = [len(assemble(ks, wrap_src(prov, prov), prov)),
             len(assemble(ks, ENSURE_SRC, prov)),
             len(assemble(ks, ENTRY_SRC, prov, ENSURE_MON=prov, ENSURE_MI=prov)),
             len(assemble(ks, ENSURE_MON_SRC, prov))]
    stub_total = sum(sizes)

    if args.moninfo_guard:
        lit_off = (total + stub_total + 3) & ~3
        moninfo_off = lit_off + 4
        ampdu_off = moninfo_off + 0x20
        tail_size = ampdu_off + 0xc
    else:
        lit_off = moninfo_off = ampdu_off = None
        tail_size = total + stub_total
    place = find_free_run(d, tail_size + 8)

    wrap_addr = place + total
    mi_addr = wrap_addr + sizes[0]
    entry_addr = mi_addr + sizes[1]
    mon_addr = entry_addr + sizes[2]

    wrap = assemble(ks, wrap_src(mi_addr, place), wrap_addr)
    ensure_mi = assemble(ks, ENSURE_SRC, mi_addr)
    entry = assemble(ks, ENTRY_SRC, entry_addr, ENSURE_MON=mon_addr, ENSURE_MI=mi_addr)
    ensure_mon = assemble(ks, ENSURE_MON_SRC, mon_addr)
    assert [len(wrap), len(ensure_mi), len(entry), len(ensure_mon)] == sizes
    blob_size = tail_size
    static_mon = place + moninfo_off if args.moninfo_guard else None
    static_ampdu = place + ampdu_off if args.moninfo_guard else None
    lit_pool = place + lit_off if args.moninfo_guard else None
    print('blob %d bytes -> %08x..%08x' % (blob_size, place, place + blob_size))
    print('  rx wrapper %08x  ensure_monitor_info %08x  entry hook %08x  ensure_mon %08x' % (
        wrap_addr, mi_addr, entry_addr, mon_addr))

    newaddr = {}
    off = 0
    for name, s, e, ce, ex in BLOCKS:
        newaddr[s] = place + off
        off += e - s
    remap_all = dict(REMAP)
    for s, na in ((b[1], newaddr[b[1]]) for b in BLOCKS):
        remap_all[s] = na

    relocs = []
    for name, s, e, ce, ex in BLOCKS:
        dst = newaddr[s]
        d[dst - BASE: dst - BASE + (e - s)] = mon[s - BASE: s - BASE + (e - s)]
        for ins in walk(md, mon, s, ce, ex):
            a = ins.address
            t = ins_target(ins)
            if t is None or s <= t < e:
                continue
            na = dst + (a - s)
            if ins.mnemonic in ('bl', 'blx'):
                if t >= BASE and t not in remap_all:
                    raise RuntimeError('unknown RAM call %08x from %08x' % (t, a))
                nt = remap_all.get(t, t)
                d[na - BASE:na - BASE + 4] = bl_encode(na, nt)
                relocs.append((name, a, 'bl', t, nt, names.get(nt, '')))
            elif ins.mnemonic in ('b', 'b.w'):
                if t >= BASE and t not in remap_all:
                    raise RuntimeError('unknown RAM tail-branch %08x from %08x' % (t, a))
                nt = remap_all.get(t, t)
                d[na - BASE:na - BASE + 4] = bw_encode(na, nt)
                relocs.append((name, a, 'b.w', t, nt, names.get(nt, '')))

    # bootstrap stubs, written right after the relocated blocks
    d[wrap_addr - BASE:wrap_addr - BASE + len(wrap)] = wrap
    d[mi_addr - BASE:mi_addr - BASE + len(ensure_mi)] = ensure_mi
    d[entry_addr - BASE:entry_addr - BASE + len(entry)] = entry
    d[mon_addr - BASE:mon_addr - BASE + len(ensure_mon)] = ensure_mon

    # enable hook at wlc_set_monitor: pub->_mon = 2, mon_info, monitor_info
    enable_hook = False
    orig_setmon = bytes(d[0x284ca0 - BASE:0x284ca0 - BASE + 4])
    if not args.no_enable:
        cur = orig_setmon
        if cur != STOCK_SETMON:
            print('!! 0x284ca0 starts with %s, expected stock prologue %s' % (
                cur.hex(), STOCK_SETMON.hex()))
            print('   base already carries a monitor-enable hook; use --no-enable')
            sys.exit(3)
        # b.w, not bl: a bl would clobber LR (the caller's return address) and
        # the entry hook would then save 0x284ca4 as the function's return
        # address -> pop {..pc} jumps back into wlc_set_monitor+4 (trap).
        d[0x284ca0 - BASE:0x284ca0 - BASE + 4] = bw_encode(0x284ca0, entry_addr)
        enable_hook = True

    # mon_info: on 20.101.91 wlc->mon_info is created by the (netmon2) monitor-enable
    # hook before wlc->monitor is set; every path that reaches these slots requires
    # wlc->monitor != 0 and pub->_mon != 0, i.e. that hook already ran.  With
    # --moninfo-guard we additionally redirect the two loads to a static mon_info
    # so the code survives a NULL wlc->mon_info.
    mon_patches = []
    if args.moninfo_guard:
        struct.pack_into('<I', d, lit_pool - BASE, static_mon)
        for fstart, reg in ((0x2cabfc, 8), (0x2ca8b4, 7)):
            dst = newaddr[fstart]
            ce = next(b[3] for b in BLOCKS if b[1] == fstart)
            for ins in walk(md, mon, fstart, ce):
                if ins.mnemonic == 'ldr.w' and '#0x41c' in ins.op_str:
                    na = dst + (ins.address - fstart)
                    d[na - BASE:na - BASE + 4] = ldrlit_encode(na, reg, lit_pool)
                    mon_patches.append((fstart, ins.address, na))
                    break
            else:
                raise RuntimeError('mon_info load not found in %08x' % fstart)

        d[static_mon - BASE: static_mon - BASE + 0x20] = b'\x00' * 0x20
        struct.pack_into('<I', d, static_mon - BASE + 0x1c, static_ampdu)
        d[static_ampdu - BASE: static_ampdu - BASE + 0xc] = b'\x00' * 0xc

    for slot, maddr in SLOTS.items():
        target = wrap_addr if slot == 0x20fb9c else newaddr[maddr]
        struct.pack_into('<I', d, slot - BASE, target | 1)
        print('slot %08x -> %08x  (%s)' % (slot, target | 1, names.get(target, 'stub')))

    open(args.out, 'wb').write(bytes(d))
    print('written %s (%d bytes)' % (args.out, len(d)))
    if args.moninfo_guard:
        print('literal pool @%08x holds %08x; static mon_ampdu @%08x' % (
            lit_pool, static_mon, static_ampdu))

    stubs = [('rx_wrapper', wrap_addr, wrap),
             ('ensure_monitor_info', mi_addr, ensure_mi),
             ('entry_hook', entry_addr, entry),
             ('ensure_mon', mon_addr, ensure_mon)]

    ok = verify(md, d, newaddr, stubs, enable_hook, entry_addr, orig_setmon)
    print('VERIFY:', 'OK' if ok else 'FAILED')

    write_report(args, names, relocs, mon_patches, newaddr, static_mon, static_ampdu,
                 stubs, enable_hook, md)
    sys.exit(0 if ok else 1)


def verify(md, d, newaddr, stubs, enable_hook, entry_addr, orig_setmon):
    ok = True
    allowed = set(REMAP.values()) | ROM_OK
    stub_addrs = {a for _, a, _ in stubs}
    wrap_addr = stubs[0][1]
    for slot, maddr in SLOTS.items():
        want = (wrap_addr if slot == 0x20fb9c else newaddr[maddr]) | 1
        v = u32(d, slot)
        if v != want:
            print('  bad slot %08x = %08x (want %08x)' % (slot, v, want))
            ok = False
        if v == HND_UNIMPL:
            print('  slot %08x still hnd_unimpl' % slot)
            ok = False
    for label, addr, blob in stubs:
        if bytes(d[addr - BASE:addr - BASE + len(blob)]) != blob:
            print('  %s bytes mismatch at %08x' % (label, addr))
            ok = False
    if enable_hook:
        if bytes(d[0x284ca0 - BASE:0x284ca0 - BASE + 4]) != bw_encode(0x284ca0, entry_addr):
            print('  wlc_set_monitor hook mismatch')
            ok = False
    else:
        if bytes(d[0x284ca0 - BASE:0x284ca0 - BASE + 4]) != orig_setmon:
            print('  wlc_set_monitor prologue changed although --no-enable')
            ok = False
    for name, s, e, ce, ex in BLOCKS:
        for ins in walk(md, d, newaddr[s], newaddr[s] + (ce - s), ()):
            t = ins_target(ins)
            if t is None or ins.mnemonic not in ('bl', 'blx', 'b', 'b.w'):
                continue
            inside = any(newaddr[b[1]] <= t < newaddr[b[1]] + (b[2] - b[1]) for b in BLOCKS)
            if not inside and t not in allowed and t not in stub_addrs:
                print('  %s: call %08x -> %08x unknown' % (name, ins.address, t))
                ok = False
    return ok


def write_report(args, names, relocs, mon_patches, newaddr, static_mon, static_ampdu,
                 stubs, enable_hook, md):
    L = ['# Relocation table (generated by native_rx_patch.py)', '',
         'Base: `%s`  Monitor: `%s`' % (args.base, args.mon), '',
         '## Placed blocks', '', '| function | monitor addr | size | new addr |',
         '|---|---|---|---|']
    for name, s, e, ce, ex in BLOCKS:
        L.append('| %s | `%08x` | %d | `%08x` |' % (name, s, e - s, newaddr[s]))
    if static_mon:
        L += ['', '`static mon_info` @ `%08x`, `static mon_ampdu` @ `%08x`' % (
            static_mon, static_ampdu)]
    L += ['', '## Bootstrap stubs', '', '| stub | addr | size | what |', '|---|---|---|---|']
    desc = {
        'rx_wrapper': 'slot 0x20FB9C points here: ensure monitor_info, then tail-call wlc_bmac_recv_monitor',
        'ensure_monitor_info': 'bcmwifi_monitor_create + corerev major/minor (ROM 0xE484/0xE4CC/0xE4D4)',
        'entry_hook': 'wlc_set_monitor entry: pub->_mon = 2, ensure mon_info and monitor_info',
        'ensure_mon': 'allocates wlc_monitor_info + mon_bsscolors + mon_ampdu (same as netmon2 ensure_mon)',
    }
    for label, addr, blob in stubs:
        L.append('| %s | `%08x` | %d | %s |' % (label, addr, len(blob), desc.get(label, '')))
    L.append('')
    if enable_hook:
        L += ['`wlc_set_monitor` @ `0x284ca0`: first 4 bytes replaced by `bl %08x` (displaced '
              '`push {r3,r4,r5,lr}; mov r4,r0` replayed by the hook).' % stubs[2][1], '']
    for label, addr, blob in stubs:
        L += ['```', '; ' + label, ]
        for i in md.disasm(blob, addr):
            L.append('%08x  %-8s %s' % (i.address, blob[i.address - addr:i.address - addr + i.size].hex(),
                                        i.mnemonic + ' ' + i.op_str))
        L += ['```', '']
    L += ['## Rewritten references', '',
          '| block | old site | kind | target 20.101.43 | target 20.101.91 | symbol |',
          '|---|---|---|---|---|---|']
    for name, a, kind, t, nt, nm in relocs:
        L.append('| %s | `%08x` | %s | `%08x` | `%08x` | %s |' % (name, a, kind, t, nt, nm))
    L += ['', '## mon_info redirects', '', '| function | old site | new site |', '|---|---|---|']
    for f, a, na in mon_patches:
        L.append('| `%08x` | `%08x` | `%08x` |' % (f, a, na))
    L += ['', '## Patched slots', '', '| slot | value | function |', '|---|---|---|']
    slot_names = {0x20f854: 'bcmwifi_monitor$wlc_recv_mon_compute_rspec',
                  0x20fb9c: 'wlc_bmac_recv_monitor (via bootstrap wrapper)',
                  0x2102b8: 'wl_sendup_monitor'}
    for slot, maddr in SLOTS.items():
        target = stubs[0][1] if slot == 0x20fb9c else newaddr[maddr]
        L.append('| `%08x` | `%08x` | %s |' % (slot, target | 1, slot_names[slot]))
    open(args.report, 'w').write('\n'.join(L) + '\n')
    print('report:', args.report)


if __name__ == '__main__':
    main()
