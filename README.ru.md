# netmon2 — релиз (кратко)

Монитор, смена канала и инъекция 802.11 на встроенном **BCM4389c1** в
**Pixel 7 Pro**, прошивка **20.101.91 r1098710**.

```
firmware/   готовые прошивки (монитор, инъекция release/debug) + хеши
build/      воспроизводимая сборка (Makefile, исходники стабов, входы)
driver/     diff-патчи драйвера (полный и минимальный)
scripts/    mon.sh (телефон), nhtool.c (ioctl-клиент)
tests/      план тестов, приёмник, тест телефона, разбор pcap, кадр probe
docs/       архитектура, результаты, полная история (NOTES.ru.md)
evidence/   pcap-доказательства кадров в эфире
```

## Быстрый старт

1. Сборка (не обязательна, прошивки уже в `firmware/`): `cd build && make`
   (нужны `python3` и `arm-none-eabi-gcc`).
2. Залить `firmware/fw_native_inject.bin` в `/data/adb/netmon2/fw_bcmdhd.bin`,
   поставить `chcon u:object_r:vendor_file:s0` и перезагрузить телефон.
3. Драйвер: применить `driver/netmon2-driver.patch` к
   `private/google-modules/wlan/bcmdhd/bcm4389` (база — см. `driver/README.md`).
4. Пользоваться:

```sh
sh /data/adb/netmon2/mon.sh start
sh /data/adb/netmon2/mon.sh chan 6
tcpdump -i radiotap0 -p -w cap.pcap
sh /data/adb/netmon2/mon.sh stop      # Wi-Fi возвращается без ребута
nhtool wlan0 inject probe.bin         # инъекция
```

## Проверено

| | |
|---|---|
| Монитор | 300–400 кадров / 6–8 с, radiotap 36 Б от прошивки, 0 трапов |
| Каналы | 2.4 ГГц (1/6/11) и 5 ГГц (36/44) |
| Инъекция release | 9 из 10 кадров в эфире, 6 Мбит/с, ch6 |
| Инъекция debug | 8 из 10 |
| Соак | 500/500 в очередь, 0 отказов, 0 трапов; 355/500 поймано в эфире |

Доказательства — `evidence/pcaps/`, разбор — `docs/RESULTS.md`.
Подробная история проекта — `docs/NOTES.ru.md`.

Лицензия кода — **GPL-3.0** (`LICENSE`). Вендорские прошивки — только для
воспроизводимости (`NOTICE.md`). Софт исследовательский, без гарантий.
