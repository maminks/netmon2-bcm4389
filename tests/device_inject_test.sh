#!/system/bin/sh
# device_inject_test.sh [count] [--chan N]
# Sends COUNT probe requests (tests/probe.bin) setting the channel before each
# frame, because Android scanning moves the radio when the STA is unassociated.
N=${1:-10}
CH=${2:-6}
MON=/data/adb/netmon2/mon.sh
NHT=/data/local/tmp/nhtool
FRAME=/data/local/tmp/probe.bin

[ -x "$NHT" ] || { echo "nhtool not found at $NHT"; exit 1; }
[ -f "$FRAME" ] || { echo "frame not found at $FRAME"; exit 1; }

t0=$(date +%s)
i=0
while [ "$i" -lt "$N" ]; do
  sh "$MON" chan "$CH" >/dev/null 2>&1
  "$NHT" wlan0 inject "$FRAME" >/dev/null 2>&1
  i=$((i+1))
done
t1=$(date +%s)
echo "sent=$i channel=$CH elapsed=$((t1-t0))s traps=$(dmesg | grep -c 'Dongle trap')"
