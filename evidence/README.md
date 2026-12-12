# Evidence

Captures made with a second Wi-Fi adapter in monitor mode on channel 6
(2437 MHz). The injected frames carry `SA 02:11:22:33:44:55`,
`SSID ROMA-INJ`, 6 Mbit/s.

| file | what it shows |
|---|---|
| `pcaps/rel_inject_9of10.pcap` | release build, 10 injections → 9 frames captured |
| `pcaps/soak500_355of500.pcap` | 500 injections → 355 frames captured (71%) |

## How to inspect

```sh
python3 ../tests/verify_pcap.py pcaps/rel_inject_9of10.pcap
tcpdump -r pcaps/rel_inject_9of10.pcap -nn -e | grep 02:11:22:33:44:55
```

Expected (release capture): 9 frames, rate 12 (=6.0 Mb/s), channel 2437,
RSSI around −30 dBm, frame control 0x40 (probe request).

## Notes

* The capture was made unfiltered (`-w` with a BPF filter sometimes matched
  nothing on this receiver); the SA grep is done afterwards.
* In the 500-frame run there is a ~3 s gap around t=7–9 s; in the same window
  4 frames appear on channels 1 and 7 — the phone moved the radio for a scan.
  This is the main source of the 29% loss, not the firmware (500/500 were
  queued according to the debug counters).
