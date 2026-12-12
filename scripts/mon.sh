#!/system/bin/sh
# netmon2 monitor control (clean native build)
#   firmware: fw_native_chan (6da3f6d0)  driver: ioctl 108
# usage: mon.sh start|stop|status|chan <ch>|reboot
DUMMY=NoSuchNet_zzz
NHT=/data/local/tmp/nhtool_fix
case "$1" in
start)
  cmd wifi connect-network "$DUMMY" open >/dev/null 2>&1
  sleep 3
  ip link set radiotap0 down 2>/dev/null
  sleep 1
  i=0
  while [ $i -lt 20 ]; do
    i=$((i+1))
    ip link set radiotap0 up 2>/tmp/mon_err && break
    sleep 0.3
  done
  if ip -o link show radiotap0 2>/dev/null | grep -q 'UP'; then
    echo "monitor: up (tries=$i)"
  else
    echo "monitor: FAILED $(cat /tmp/mon_err 2>/dev/null)"
    exit 1
  fi
  ;;
chan)
  ch="$2"
  case "$ch" in ''|*[!0-9]*) echo "usage: mon.sh chan <channel>"; exit 1;; esac
  if [ "$ch" -le 14 ]; then
    cs=$((ch | 0x1000))
  else
    cs=$((ch | 0x1000 | 0xC000))
  fi
  "$NHT" wlan0 iovar chanspec "$cs" 2>&1 | head -1
  echo "channel: $ch (chanspec 0x$(printf %04x $cs))"
  ;;
stop)
  ip link set radiotap0 down 2>/dev/null
  id=$(cmd wifi list-networks | awk '/NoSuchNet_zzz/ {print $1; exit}')
  [ -n "$id" ] && cmd wifi forget-network "$id" >/dev/null 2>&1
  sleep 1
  [ -x "$NHT" ] && "$NHT" wlan0 wlcmd 108 0 >/dev/null 2>&1
  sleep 1
  cmd wifi set-wifi-enabled disabled >/dev/null 2>&1
  sleep 2
  cmd wifi set-wifi-enabled enabled >/dev/null 2>&1
  i=0
  while [ $i -lt 15 ]; do
    i=$((i+1))
    cmd wifi status | grep -q 'is connected' && break
    sleep 2
  done
  if cmd wifi status | grep -q 'is connected'; then
    echo "monitor: stopped, wifi back"
  else
    echo "monitor: stopped, wifi NOT back (mon.sh reboot)"
  fi
  ;;
reboot)
  echo "rebooting..."
  reboot
  ;;
status)
  ip -o link show radiotap0 2>/dev/null | head -1
  cmd wifi status | head -4
  ;;
*)
  echo "usage: $0 start|stop|status|chan <ch>|reboot"
  ;;
esac
