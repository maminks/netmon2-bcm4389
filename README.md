# netmon2 вЂ” release package

Monitor mode, channel control and raw 802.11 frame injection on the built-in
**BCM4389c1** of the **Pixel 7 Pro** (cheetah), firmware **20.101.91 r1098710**.

This folder is meant to be self-contained: firmware images, reproducible build,
driver patch, device/receiver scripts, tests and the captured evidence.

```
firmware/   ready-to-flash images (monitor, +injection release/debug) + hashes
build/      reproducible build: Makefile, patch sources, inputs, expected hashes
nexmon/     nexmon-style patch: src/netmon2_*.c + how to drop into a nexmon checkout
driver/     driver diff patches (full and minimal) against the kernel revision
scripts/    mon.sh (device), nhtool.c (ioctl client)
tests/      test plan, receiver test, device test, pcap verifier, probe frame
docs/       architecture, measured results, full Russian history/notes
evidence/   pcaps that prove frames on air
README.md   this file
```

## Quick start

**1. Build (optional вЂ” prebuilt images are in `firmware/`):**

```sh
cd build && make        # needs python3 + arm-none-eabi-gcc
```

**2. Put the firmware on the phone (root):**

```sh
adb push firmware/fw_native_inject.bin /data/local/tmp/fw.bin
adb shell su -c 'cp /data/local/tmp/fw.bin /data/adb/netmon2/fw_bcmdhd.bin && \
  chmod 644 /data/adb/netmon2/fw_bcmdhd.bin && \
  chcon u:object_r:vendor_file:s0 /data/adb/netmon2/fw_bcmdhd.bin && reboot'
```

The file is bind-mounted over `/vendor/firmware/fw_bcmdhd.bin` by the KernelSU /
Magisk module. The dongle firmware is loaded once at boot вЂ” reboot is required.

**3. Driver:** apply `driver/netmon2-driver.patch` to
`private/google-modules/wlan/bcmdhd/bcm4389` at the base revision listed in
`docs/ARCHITECTURE.md` / `driver/README.md`, build `bcmdhd4389` and install it
into `vendor_dlkm` (or use your own image build).

**4. Use:**

```sh
su
sh /data/adb/netmon2/mon.sh start     # drive a dummy network + radiotap0 up
sh /data/adb/netmon2/mon.sh chan 6
tcpdump -i radiotap0 -p -w /sdcard/cap.pcap
sh /data/adb/netmon2/mon.sh stop      # Wi-Fi comes back without reboot
```

Injection:

```sh
nhtool wlan0 inject probe.bin         # ioctl 408, plain 802.11 frame
```

## Verified results

| | |
|---|---|
| Monitor | 300вЂ“400 frames / 6вЂ“8 s, radiotap 36 B from firmware, 0 traps |
| Channels | 2.4 GHz (1/6/11) and 5 GHz (36/44) |
| Injection release | 9/10 frames on air, 6 Mbit/s, ch6 |
| Injection debug | 8/10 frames on air |
| Soak | 500/500 queued, 0 rejects, 0 traps; 355/500 captured on air |
| Scan-reject (driver) | scans rejected while monitor is active; 852/852 frames on ch2, 22 rejects / 20 s |

Evidence: `evidence/pcaps/*.pcap` вЂ” see `evidence/README.md`.
Details: `docs/RESULTS.md`.

## Hashes

`SHA256SUMS.txt` (root) covers every file in this package.
Image hashes:

```
6da3f6d0вЂ¦  fw_native_chan.bin        monitor + channel stub
b4f6ad0eвЂ¦  fw_native_inject.bin      + injection (release)
885b9eccвЂ¦  fw_native_inject_v2.bin   + injection with debug counters
```

## License / disclaimer

Patch code: **GPL-3.0** (see `LICENSE`), consistent with nexmon.
Vendor firmware blobs are included only for reproducibility (see `NOTICE.md`).
Research software, no warranty; keep stock images for recovery.

Credits: nexmon (Seemoo Lab, TU Darmstadt) for the toolchain, patching approach
and structure definitions.

