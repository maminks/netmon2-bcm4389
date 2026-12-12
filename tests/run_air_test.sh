#!/bin/bash
# run_air_test.sh [channel] [seconds] [iface]
# Receiver side: put the adapter into monitor mode, capture for SECONDS,
# then report how many frames carried our injected SA.
set -u
CH=${1:-6}
SECS=${2:-30}
IF=${3:-wlan0}
SA="02:11:22:33:44:55"
OUT=${OUT:-/tmp/air.pcap}

command -v iw >/dev/null || { echo "need iw"; exit 1; }
command -v tcpdump >/dev/null || { echo "need tcpdump"; exit 1; }
[ "$(id -u)" = 0 ] || { echo "run as root"; exit 1; }

ip link set "$IF" down
iw dev "$IF" set type monitor
ip link set "$IF" up
iw dev "$IF" set channel "$CH"
echo "receiver $IF monitor ch$CH, capturing $SECS s -> $OUT"
rm -f "$OUT"
timeout "$SECS" tcpdump -i "$IF" -nn -e -s 0 -w "$OUT" 2>/tmp/air.log
echo "captured: $(tcpdump -r "$OUT" -nn 2>/dev/null | wc -l) frames total"
echo "ours:     $(tcpdump -r "$OUT" -nn -e 2>/dev/null | grep -c "$SA")"
tcpdump -r "$OUT" -nn -e 2>/dev/null | grep "$SA" | head -n 5
