# Release manifest

**Version:** 1.0 (2026-12-13)
**Target:** Pixel 7 Pro (cheetah), Broadcom BCM4389c1, firmware 20.101.91 r1098710,
Android 14 kernel 6.1.162, root (KernelSU/Magisk)

## Contents

| path | description |
|---|---|
| `firmware/fw_native_chan.bin` | monitor + channel control |
| `firmware/fw_native_inject.bin` | + frame injection (release) |
| `firmware/fw_native_inject_v2.bin` | + injection with debug counters |
| `build/` | reproducible build (Makefile, stub sources, inputs, expected hashes) |
| `driver/netmon2-driver.patch` | driver diff vs kernel `1366c40` (full, tested) |
| `driver/netmon2-driver-minimal.patch` | only the monitor ioctl change |
| `scripts/mon.sh` | device control: start/stop/status/chan |
| `scripts/nhtool.c` | ioctl client (inject, read, iovar, deauth, probe) |
| `tests/` | test plan, receiver/device scripts, pcap verifier, probe frame |
| `docs/ARCHITECTURE.md` | how it works (addresses, hooks, data paths) |
| `docs/RESULTS.md` | measured results and loss analysis |
| `docs/NOTES.ru.md` | full project history (Russian) |
| `docs/FINAL-20261213.ru.md` | final state summary (Russian) |
| `evidence/pcaps/` | captures proving frames on air |

## Image hashes

```
6da3f6d039034883ef8e7a3886f602332022984382df421d5b584e7f91f7622f  fw_native_chan.bin
b4f6ad0e3375f54119d8c5f2dabc860989de3e505fba676d084d3c89239254a9  fw_native_inject.bin
885b9eccf7e31505550fcf4090f64484a78f38a61363151dc7dab0e702de0d2c  fw_native_inject_v2.bin
```

Build reproducibility: `cd build && make` regenerates all three images and
`make verify` compares them to `build/expected.sha256`.

## Known limitations

* 5 GHz injection not tested (monitor/channel on 5 GHz verified).
* On air ~71% of a 500-frame burst is captured вЂ” receiver + Android scanning
  (channel drift), not firmware (500/500 queued).
* Driver patch includes an optional monitor-netdev TX path; the released
  injection path does not need it.
* `airmon-ng` is incompatible with this driver/monitor design; use `mon.sh`.

## Integrity

`SHA256SUMS.txt` in the root covers every file of this package.

