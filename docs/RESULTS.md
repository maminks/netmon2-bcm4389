# Measured results

Environment: Pixel 7 Pro (cheetah), fw 20.101.91 r1098710, release build
`b4f6ad0e` unless stated. Receiver: external USB Wi-Fi adapter in monitor mode
on channel 6 (2437 MHz). Frames are probe requests with `SA 02:11:22:33:44:55`,
`SSID ROMA-INJ`, sent at 6 Mbit/s.

## Monitor

* `radiotap0` up, `tcpdump` on 2.4 GHz: 300–400 frames per 6–8 s.
* Radiotap from firmware: 36 bytes (TSFT, flags, rate, channel, signal).
* Channel check (frequencies seen in radiotap): ch1→2412, ch6→2437,
  ch11→2462, ch36→5180, ch44→5220.
* 0 dongle traps during all tests.

## Injection

| Test | Sent | Captured | Notes |
|---|---|---|---|
| debug build, 10 frames | 10 | 8 | 6 Mbit/s, ch6 |
| release build, 10 frames | 10 | 9 | `pcaps/rel_inject_9of10.pcap` |
| release build, 500 frames | 500 | 355 (71%) | `pcaps/soak500_355of500.pcap` |
| firmware soak (debug counters) | 500 | 500/500 queued | 0 rejects, 0 traps |

Example capture line (tcpdump, receiver side):

```
15:34:00.643195 6.0 Mb/s 2437 MHz 11g -32dBm signal
    BSSID:ff:ff:ff:ff:ff:ff DA:ff:ff:ff:ff:ff:ff SA:02:11:22:33:44:55
    Probe Request (ROMA-INJ) [1.0* 2.0* 5.5* 11.0* Mbit]
```

## Loss analysis (500-frame run)

Per-second capture counts show a steady 10–14 frames/s with one blackout of
~3 s (gaps of 1.46 s and 1.80 s around t=7–9 s). In the same window 4 frames
were seen on channels 1 and 7 — i.e. the phone moved the radio for a scan.

Frequencies of captured frames: 351 × 2437 MHz, 2 × 2412 MHz, 2 × 2442 MHz.

Conclusion: the firmware queues every frame (500/500 with `ret=1`); losses on
air come from (a) Android scanning because the STA is unassociated, and
(b) monitor-mode reception losses on the capture adapter.

## Reproducing the capture

```sh
# phone
sh /data/adb/netmon2/mon.sh start
for i in 1 2 3 4 5; do
  sh /data/adb/netmon2/mon.sh chan 6
  nhtool wlan0 inject /data/local/tmp/probe.bin
done

# receiver, monitor on channel 6
tcpdump -i wlan0 -nn -e -w cap.pcap
# then filter offline: tcpdump -r cap.pcap -nn -e | grep 02:11:22:33:44:55
```

Note: on some receivers a BPF filter with `-w` did not match; capturing
unfiltered and grepping afterwards always works.
