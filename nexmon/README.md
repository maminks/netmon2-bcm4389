# netmon2 as a nexmon patch

This directory is laid out the way the [nexmon](https://github.com/seemoo-lab/nexmon)
repository expects a patch to be added:

```
patches/bcm4389c1/20_101_91_r1098710/
├── version.mk                      (already exists in nexmon)
└── nexmon/
    ├── Makefile                    (already exists)
    ├── patch.ld                    (already exists)
    └── src/
        ├── netmon2_inject.c        (new — frame injection, ioctl 408)
        └── netmon2_channel.c       (new — monitor channel sync)
driver/
└── netmon2-driver.patch            (change for the bcmdhd driver, not nexmon's brcmfmac)
```

Everything else (`patch.c` with ucode relocation/reclaim, `monitormode.c`,
`ioctl.c`, `Makefile`, `patch.ld`, `version.mk`, `firmwares/…`) is taken from
the nexmon tree unchanged. No files from `firmwares/` are copied here.

## How to apply

```sh
git clone https://github.com/seemoo-lab/nexmon
cd nexmon
cp -r <this>/patches/bcm4389c1/20_101_91_r1098710/nexmon/src/netmon2_*.c \
      patches/bcm4389c1/20_101_91_r1098710/nexmon/src/
source setup_env.sh
cd patches/bcm4389c1/20_101_91_r1098710/nexmon
make
```

Verified with the nexmon 2.2.2 tree and its bundled gcc 5.4 toolchain:
the two files compile with `-Wall -Werror`, the plugin emits the expected
patch entries, and the linker places the code in the patch region:

```
gen/nexmon.pre:
  0x00286888 PATCH obj/netmon2_channel.o bl_netmon2_chan
  0x00284ae4 PATCH obj/netmon2_inject.o  b_netmon2_doioctl
```

Resulting branch instructions in the produced image:

```
0x284AE4: b.w  <netmon2_doioctl_hook>     (was: push.w {r4,r5,r6,r7,r8,sb,sl,lr})
0x286888: bl   <netmon2_chan_stub>        (was: bl wlc_monitor_phy_cal)
```

## What the two files do

### `netmon2_inject.c`

* Patch site `0x284AE4` (`wlc_doioctl_patch` entry), macro `BPatch` — a plain
  `b` branch, so `lr` keeps the caller return address.
* The hook replays the overwritten `push.w`, handles `NEX_INJECT_FRAME (408)`,
  and for every other command continues at `0x284AE8`, i.e. behaves exactly as
  before for all other ioctls.
* Buffer format (same as nexmon's bcm4375 dialect):
  `TLV { u16 len; u16 type; u8 frame[] }`, optional radiotap prefix.
* Send path: `hnd_pkt_get` → clear `pkttag` → set `data/head_off/len` →
  `wlc_lifetime_set` → `wlc_sendctl(..., rspec=12 /* 6 Mbit/s */)` →
  `wlc_send_q`.
* RSDB: if `wlc->monitor` is zero, the other wlc instance is used.

### `netmon2_channel.c`

* Patch site `0x286888`, `BLPatch` — this is the
  `wlc_monitor_phy_cal(mi)` call inside `wlc_doiovar_patch`, **not**
  `wlc_set_chanspec` (0x2858D8).
* The stub sets `mi->chanspec = wlc->chanspec` and calls the original
  calibration. Needed because the native monitor keeps its own chanspec.

## Rules / conventions followed

* GPL-3.0 header in every new file (nexmon is GPL-3.0).
* `#pragma NEXMON targetregion "patch"` — code goes to the patch region.
* Patch sites use `patcher.h` macros (`BPatch`, `BLPatch`), no hard-coded
  branch bytes.
* File names are descriptive (`netmon2_*.c`), functions are `static` where
  possible, no new dependencies on headers outside `patches/include` and
  `firmwares/<chip>/<fw>/`.
* No vendor firmware or generated files are added to the patch tree.
* Build verified with `make` (with `setup_env.sh` sourced), `-Wall -Werror`.

## What is not part of this patch

* **Monitor RX transplant.** The three monitor-RX functions used by the
  released firmware were relocated as machine code from the 20.101.43
  monitor build of the same chip; that is a binary patch, not C, and cannot be
  expressed in this Makefile. It lives in the release as
  `firmware/fw_native_chan.bin` with hashes and a documented pipeline
  (`build/`), not as source in `patches/`.
* **Driver.** nexmon's `patches/<chip>/<fw>/driver` is for `brcmfmac`; the
  Pixel uses `bcmdhd` from `vendor_dlkm`. The change is shipped separately as
  `driver/netmon2-driver.patch` against the Android kernel module, with the
  base commit and links in `driver/README.md`.
* **Firmware images.** Kept out of this tree; the nexmon `firmwares/` entry for
  `bcm4389c1/20_101_91_r1098710` is used as-is.

## Coexistence with the existing `monitormode.c`

If the patch directory already contains a `monitormode.c` that answers ioctl
408, keep only one of them. `netmon2_inject.c` does not depend on that file;
it only needs the monitor state (`wlc->monitor`, `mon_info`) to be initialised
by the monitor patch.
