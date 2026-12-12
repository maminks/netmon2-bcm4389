# nhtool

Small ioctl client used for everything on the device (read/dump memory,
inject frames, deauth/probe helpers). Built statically for aarch64.

## Build

With the Android NDK:

```sh
$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android30-clang \
    -O2 -static -o nhtool nhtool.c
adb push nhtool /data/local/tmp/nhtool
adb shell chmod 755 /data/local/tmp/nhtool
```

or with a cross gcc:

```sh
aarch64-linux-gnu-gcc -O2 -static -o nhtool nhtool.c
```

## Commands

```
nhtool <iface> read <addr_hex> <len>          # NEX_READ_MEM (429)
nhtool <iface> dump <addr_hex> <len> <out>    # same, to a file
nhtool <iface> inject <frame.bin>             # NEX_INJECT_FRAME (408)
nhtool <iface> inject-pcap <file> [n] [ms]    # frames from a pcap
nhtool <iface> probe [ssid] [n]               # probe requests
nhtool <iface> deauth <bssid> [client|bcast] [n]
nhtool <iface> iovar <name> <value>
nhtool <iface> wlcmd <cmd> <int>
```

`inject` sends a plain 802.11 frame (no radiotap); the firmware wraps it in
`TLV {u16 len; u16 type; frame[]}`.

`read` / `dump` use `NEX_READ_MEM` (429), which is handled by the base firmware
(part of `fw_native_chan` and therefore present in every build). The debug build
additionally exposes injection counters at `0x320FA0`.
