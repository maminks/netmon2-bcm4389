# Architecture

Target: BCM4389c1, firmware 20.101.91 r1098710 (RAM image 1 764 018 bytes,
loaded at `0x200000`), driver `bcmdhd4389` (PCIe), Android 14 kernel 6.1.

## Memory map

| Region | Address | Notes |
|---|---|---|
| Mask ROM | `0x000000–0x1DB000` | `hnd_pkt_get 0x160DC`, `wlc_sendctl 0xA66B0`, `wlc_monitor_fp 0x158098`, `wlc_lowest_scb_rspec 0x18A5A8` |
| RAM firmware | `0x200000 + file_offset` | ends at `0x3AEAB2` |
| Free padding used by patches | `0x32051C–0x320FF8` | verified by reading live memory |
| nexmon patch region | `0x39CDD0–0x3ACDD0` | reclaim + ucode relocation, contains the debug 429 handler |

File offset = `address − 0x200000` inside the RAM window.

## Firmware components

### 1. attach-init (monitor state)

Retail firmware never creates `wlc_monitor_info`. The patch adds a small
initialiser that runs from a call site in the attach path, allocates the
structure and its two sub-buffers with the firmware's own `osl_mallocz`, stores
`wlc`, sets `chanspec`, and publishes it in `wlc->mon_info` (`+0x41c`), then sets
`pub->_mon = 1`.

`wlc_monitor_info` (packed, `0x20` bytes):

| off | field |
|---|---|
| 0x00 | `wlc` |
| 0x04 | `mon_cal_timer` |
| 0x08 | `mon_bsscolors` |
| 0x0c | `promisc_bits` |
| 0x10 | `monitor_flags` |
| 0x14 | `timer_active` (+3 pad) |
| 0x18 | `chanspec` (+2 pad) |
| 0x1c | `mon_ampdu` |

### 2. Monitor RX (transplanted)

In 20.101.91 the monitor RX half is `hnd_unimpl`: the slots point to
`hnd_pkt_free`/`printf`/`_hnd_die`. The bodies are taken from the 20.101.43
`monitor2` build of the same chip and relocated into free slots:

| slot (91) | new location | function |
|---|---|---|
| `0x20F854` | `0x320945` | `wlc_bmac_recv_monitor` |
| `0x2102B8` | `0x3209C5` | `wlc_recv_mon_compute_rspec` |
| `0x20FB9C` | `0x320BDD` | `wl_sendup_monitor` |

Radiotap is built by the firmware itself (ROM `wlc_monitor_fp`): 36 bytes with
TSFT, flags, rate, channel and signal.

### 3. Channel control

`wlc_set_chanspec` (`0x2858D8`) is left untouched. The hook is inside
`wlc$wlc_doiovar_patch` (`0x286488…0x286998`), at the call to
`wlc_monitor_phy_cal(mi)`:

```
28687a  ldr.w r1,[r5,#0x120]   ; wlc->monitor
28687e  ldr.w r0,[r5,#0x41c]   ; wlc->mon_info   (r0 = mi)
286888  bl    0x125BB4         ; wlc_monitor_phy_cal(mi)
```

18-byte stub at `0x320D80`:

```
push {r4,lr}
mov  r4,r0
ldr  r3,[r4]            ; mi->wlc
ldrh r3,[r3,#0x23a]     ; wlc->chanspec
strh r3,[r4,#0x18]      ; mi->chanspec
bl   0x125BB4           ; vendor calibration
pop  {r4,pc}
```

and `bl 0x125BB4` → `bl 0x320D80` at `0x286888`.

### 4. Injection

Hook at the entry of `wlc_doioctl_patch` (`0x284AE4`, the 4-byte
`push.w {r4,r5,r6,r7,r8,sb,sl,lr}` is replaced by `b.w 0x320DA0`). The stub
re-executes the original prologue, handles `cmd == 408`, and for every other
command jumps to `0x284AE8` (the body), so all other ioctls behave exactly as
before.

`cmd 408` buffer: `TLV { u16 len; u16 type; u8 frame[] }`, `len` includes the
4-byte header, several TLVs may follow. An optional radiotap prefix is stripped
when present.

Send path:

```
hnd_pkt_get(osh, flen + 256)
zero pkt+0x10..0x3b          (flags and pkttag; sendctl reads bsscfg at pkt+0x25)
p->data += 256; p->head_off += 256; p->len = flen; copy frame
wlc_lifetime_set(wlc, p, 0x7d000)
wlc_sendctl(wlc, p, qi, scb, fifo=0, rspec=12, enq=0)
wlc_send_q(wlc, qi)
```

* `scb = *(band + 0x10)`, `qi = wlc->active_queue (+0x31c)`.
* RSDB: if `wlc->monitor (+0x120)` is zero, the stub follows
  `wlc_rsdb_get_other_wlc` and uses the instance that has monitor enabled.
* `rspec = 12` is 6 Mbit/s in 500 kbit/s units. With `rspec = 0` the firmware
  calls `wlc_lowest_scb_rspec` for the dummy `hwrs_scb`, gets an unusable rate
  and silently drops the frame while still returning success — this was the
  main reason injected frames never appeared on air.

## Driver

One change, monitor only: `dhd_set_monitor_ioctl` uses the legacy
`WLC_SET_MONITOR` ioctl (108) instead of the `monitor` iovar, which this ROM
does not register. Patch: `driver/netmon2_driver.patch`.

The injection path does not touch the driver at all.
