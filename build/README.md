# build — самодостаточная сборка прошивок netmon2

Воспроизводит **байт-в-байт** обе прошивки инъекции (release и debug);
стаб канала собирается из `fw_native_final2.bin` фиксированными байтами.

## Что нужно

* `python3` (только stdlib);
* `arm-none-eabi-gcc` для блоба инъекции. В Kali он уже есть в дереве nexmon:
  `/home/kali/nexmon/buildtools/gcc-arm-none-eabi-5_4-2016q2-linux-x86/bin/`
  (Makefile подхватывает его сам; иначе `make GCC=...`).

Всё остальное — в `input/` (стоковые прошивки и карты символов).

## Сборка

```sh
cd /home/kali/netmon2_clean/build
make            # chan + inject + verify
make verify     # только сверка sha256 с expected.sha256
make clean
```

Результат — в `out/`:

| файл | sha256 |
|---|---|
| `fw_native_chan.bin` | `6da3f6d0…` |
| `fw_native_inject.bin` (release) | `b4f6ad0e…` |
| `fw_native_inject_v2.bin` (debug) | `885b9ecc…` |

`make verify` падает, если хеш не совпал — то есть сборка проверяема, а не
«на глаз».

## Что внутри

```
input/   fw_native_final2.bin        (база монитора, 11569392)
         fw_native_chan.bin          (эталон для verify)
         fw_20.101.91_stock.bin      (вендор)
         fw_20.101.43_monitor2.bin   (вендор, источник RX-функций)
         maps/                       (карты символов 91 и 43)
src/     inject/inject_hook_rel.c    (наш стаб, release)
         inject/inject_hook_dbg.c    (наш стаб, debug, со счётчиками)
         inject/link.ld              (линковка на 0x320DA0)
         monitor/channel_stub.hex    (18 байт стаба канала — как есть)
tools/   patch_chan.py               (final2 -> chan)
         patch_inject.py             (chan + blob -> inject)
         build_blob.sh               (gcc: .c -> blob)
         native_rx_patch.py          (опционально: перенос RX из 20.101.43)
out/     результат
```

## Что именно патчится

**Канал** (`patch_chan.py`):

```
0x320D80  18 Б  стаб: push/mov/ldr/ldrh/strh/bl phy_cal/pop
0x286888   4 Б  bl 0x125BB4  ->  bl 0x320D80   (внутри wlc_doiovar_patch)
```

**Инъекция** (`patch_inject.py`):

```
0x284AE4   4 Б  push.w {...} -> b.w 0x320DA0   (вход wlc_doioctl_patch)
0x320DA0  N Б  блоб из src/inject/*.c, линкован на этот адрес
```

Стаб инъекции (release) обрабатывает `cmd == 408`:

```
TLV {u16 len; u16 type; frame[]}
  -> проверки monitor/scb/qi/bsscfg
  -> hnd_pkt_get(osh, flen+256)
  -> обнуление pkttag (pkt+0x10..0x3b)
  -> data/head_off += 256, len = flen
  -> wlc_lifetime_set(wlc, p, 0x7d000)
  -> wlc_sendctl(wlc, p, qi, scb, 0, rspec=12, 0)
  -> wlc_send_q(wlc, qi)
```

`rspec = 12` (6 Мбит/с) обязателен: при `0` прошивка берёт rate у служебного
`hwrs_scb` и кадр молча не передаётся.

## Проверка на живом устройстве

```sh
# телефон
sh /data/adb/netmon2/mon.sh start
for i in 1 2 3; do
  sh /data/adb/netmon2/mon.sh chan 6
  /data/local/tmp/nhtool_fix wlan0 inject /data/local/tmp/probe.bin
done

# приёмник (Kali, monitor ch6)
tcpdump -i wlan0 -nn -e 'type mgt and wlan addr2 02:11:22:33:44:55'
```

## Ограничения воспроизводимости

`fw_native_final2.bin` (база монитора) вендорится готовым: это результат
переноса RX-функций из 20.101.43 и attach-init, исторически собранный поверх
своей ветки. Скрипт переноса `tools/native_rx_patch.py` приложен для аудита,
но побайтовое совпадение с базой не гарантирует — база зафиксирована хешем.
Слой инъекции и стаб канала воспроизводятся полностью.
