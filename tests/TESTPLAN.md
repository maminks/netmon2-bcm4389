# Test plan

Everything below was executed on the reference device (Pixel 7 Pro, firmware
20.101.91, root). Timings are for a quiet 2.4 GHz channel 6.

## 0. Preconditions

* firmware flashed (`firmware/fw_native_inject.bin`), device rebooted, Wi-Fi
  connects normally;
* driver from `driver/README.md` installed;
* `mon.sh` and `nhtool` in `/data/adb/netmon2` and `/data/local/tmp`;
* receiver (second Wi-Fi adapter) on the same channel, monitor mode.

`dmesg | grep -c "Dongle trap"` must be 0 after boot.

## 1. Monitor

```sh
su
sh /data/adb/netmon2/mon.sh start
ip -o link show radiotap0          # state UP
timeout 6 tcpdump -i radiotap0 -nn -c 50 -w /tmp/mon.pcap
```

Expected: ~50 frames within the timeout, radiotap header 36 bytes, frames are
beacons/data from the air, 0 dongle traps.

## 2. Channel

```sh
sh /data/adb/netmon2/mon.sh chan 1
sh /data/adb/netmon2/mon.sh chan 6
sh /data/adb/netmon2/mon.sh chan 36
```

Expected radiotap frequencies: 2412, 2437, 5180.

## 3. Injection (single)

Receiver:

```sh
sudo ip link set wlan0 down; sudo iw dev wlan0 set type monitor
sudo ip link set wlan0 up;   sudo iw dev wlan0 set channel 6
sudo tcpdump -i wlan0 -nn -e -w /tmp/air.pcap
```

Phone:

```sh
sh /data/adb/netmon2/mon.sh chan 6
nhtool wlan0 inject /data/local/tmp/probe.bin
```

Expected on the receiver: `SA:02:11:22:33:44:55  Probe Request (ROMA-INJ)`,
6.0 Mb/s, 2437 MHz.

## 4. Injection (burst)

```sh
sh tests/device_inject_test.sh 10        # 10 frames, channel set before each
```

Expected: most frames on air (8–9 of 10 in our runs); 0 traps.

## 5. Soak

```sh
sh tests/device_inject_test.sh 500      # ~40 s
```

Expected: 500/500 accepted by the firmware (`ret=1`), 0 traps. Air capture
ratio depends on the receiver and on channel drift (we measured 71%).

## 6. Verify a capture

```sh
python3 tests/verify_pcap.py /tmp/air.pcap
```

Prints: number of our frames, rate, channel, RSSI, gaps > 0.2 s.

## Pass criteria

* monitor: frames + radiotap + `radiotap0` stays up;
* channels: correct frequencies in radiotap;
* injection: frames with the expected SA/SSID/rate on air;
* stability: 0 `Dongle trap` in `dmesg` after every step.
