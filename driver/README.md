# Driver patches

Base kernel project (what was built and tested):

* project: `kernel/google-modules/wlan/bcmdhd/bcm4389`
  <https://android.googlesource.com/kernel/google-modules/wlan/bcmdhd/bcm4389>
* base commit: `1366c40e1c7e70cde31a4c1f1fd91d189a251714`
  ("Update kernel to ab/13436313", 2025-06-07)
  <https://android.googlesource.com/kernel/google-modules/wlan/bcmdhd/bcm4389/+/1366c40e1c7e70cde31a4c1f1fd91d189a251714>
* manifest branch: `android-gs-pantah-6.1-android16`
  <https://android.googlesource.com/kernel/manifest/+/refs/heads/android-gs-pantah-6.1-android16>
* build docs: <https://source.android.com/docs/setup/build/building-pixel-kernels>

## Files

| file | what |
|---|---|
| `netmon2-driver.patch` | full diff vs `1366c40` (7 files) — exactly what was compiled into the tested `bcmdhd4389.ko` (`46edbd84…`) |
| `netmon2-driver-minimal.patch` | only `dhd_set_monitor_ioctl` (kept for reference; applies to a tree that has the `monitor` iovar hack) |

## What the full patch does

* `dhd_linux.c`
  * `dhd_monitor_open/stop`: drop the "Monitor mode is not enabled in FW cap"
    check — this firmware does not advertise the cap.
  * `dhd_set_monitor_ioctl`: uses the legacy `WLC_SET_MONITOR` ioctl (108)
    (same as stock; documented because older trees had an iovar variant).
  * `dhd_monitor_start`: real TX from the monitor netdev (raw 802.11 →
    `__dhd_sendpkt(..., TRUE)`) instead of freeing the skb. *Optional for
    injection* — the released injection path is the firmware ioctl 408.
* `dhd.h`, `dhd_linux_priv.h`, `dhd_linux_tx.c`, `dhd_linux_lb.c` — plumb the
  `mon_tx` flag through `__dhd_sendpkt`.
* `dhd_msgbuf.c`
  * RX: deliver monitor frames even without `BCMPCIE_PKT_FLAGS_FRAME_802_11`.
  * TX: when `mon_tx`, skip Ethernet header construction (raw 802.11).

## Apply

```sh
cd <kernel>/private/google-modules/wlan/bcmdhd/bcm4389
git apply netmon2-driver.patch
```

Checked with `git apply --check` on a clean `1366c40` checkout: OK.
