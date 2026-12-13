# Драйвер bcmdhd4389: scan-reject при активном мониторе

Постоянная установка — через образ `vendor_dlkm` (документированная процедура:
`FLASH-KERNEL-STEP2.md`, `RESUME-20261211.md`). `post-fs-data`/`rmmod` не
используются.

## Зачем

Android-скан-движок перебивает `chanspec` монитора: радио уходит на ch6/ch13,
и handshake на целевом канале не ловится. Патч отклоняет `cfg80211`-скан,
пока включён монитор, — радио остаётся на нашем канале.

Замер до/после (20 с на ch2):

| | кадры на 2417 МГц | прочие каналы |
|---|---|---|
| без патча | 49 | 2803 (ch6) + 411 (ch13) |
| с патчем | **2665 из 2665** | 0 |

За те же 20 секунд драйвер отклонил **21** скан
(`dmesg | grep -c "scan rejected"`).

## Патч

Файл: `private/google-modules/wlan/bcm4389/wl_cfgscan.c`.
Бэкап исходника: `wl_cfgscan.c.bak_netmon2`.
Полный diff: `driver/netmon2_driver.patch` (`dhd_linux.c` + `wl_cfgscan.c`);
только scan-reject: `driver/netmon2-scan-reject.patch`.

```diff
@@ -98,6 +98,8 @@
 #define WPS_REQ_TYPE_ENROLLEE 0x01
 #define SCAN_WAKE_LOCK_MARGIN_MS 500
 
+extern bool dhd_monitor_enabled(dhd_pub_t *dhd, int ifidx);
+
 #if defined(WL_CFG80211_P2P_DEV_IF)
@@ -2766,6 +2768,11 @@
 
 	WL_DBG(("Enter\n"));
 	RETURN_EIO_IF_NOT_UP(cfg);
+	/* netmon2: do not let Android scans steal the radio from the monitor channel */
+	if (dhd_monitor_enabled((dhd_pub_t *)(cfg->pub), 0)) {
+		WL_ERR(("scan rejected: monitor mode active\n"));
+		return -EBUSY;
+	}
 
 #ifdef DHD_IFDEBUG
```

`dhd_monitor_enabled()` — штатная функция драйвера (`dhd_linux.c`), истинна,
когда создан monitor-интерфейс (`dhd->info->monitor_type != 0`).

## Сборка

Дерево: `/home/kali/android-kernel`, конфиг `pantah`.

GKI-префабы build `13202960` на `androidbuildinternal` отдают 404, поэтому
все `gki_prebuilts_*` переопределены локальными файлами из
`out/pantah/dist` (каталог `/home/kali/local_repos`):

```bash
cd /home/kali/android-kernel
R=/home/kali/local_repos
FLAGS=""
for d in $R/gki_prebuilt*; do
  n=$(basename "$d"); FLAGS="$FLAGS --override_repository=$n=$d"
done
tools/bazel build --config=pantah \
  //private/google-modules/wlan/bcm4389:bcmdhd4389 $FLAGS
```

Результат:

| | |
|---|---|
| файл | `bazel-bin/private/google-modules/wlan/bcm4389/bcmdhd4389/bcmdhd4389.ko` |
| размер | 8 882 048 |
| sha256 | `4519f5581468acc1365902ea3ec77cafaf8add42b667ccdd83c86fab5bfd6659` |
| vermagic | `6.1.162-android14-11-maybe-dirty SMP preempt mod_unload modversions aarch64` |

Проверка патча в дизассемблере:

```bash
aarch64-linux-gnu-objdump -d --disassemble=wl_cfg80211_scan bcmdhd4389.ko \
  | grep -A3 -B2 dhd_monitor_enabled
# ... bl dhd_monitor_enabled
# ... mov w20, #0xfffffff0   (-EBUSY)
```

## Образ vendor_dlkm

База — точный дамп текущего раздела `vendor_dlkm` с телефона
(`vendor_dlkm_before.img`, 80 МБ, sha `77ed8a63…`, внутри
`bcmdhd4389.ko` `6e905260…`). Меняется только `bcmdhd4389.ko`,
остальные 336 модулей не трогаются.

```bash
cd /home/kali
IMG=vendor_dlkm_scanreject.img
cp -f vendor_dlkm_before.img $IMG
debugfs -w -R "rm /lib/modules/bcmdhd4389.ko" $IMG
debugfs -w -R "write /home/kali/bcmdhd4389_scanreject.ko /lib/modules/bcmdhd4389.ko" $IMG
debugfs -w -R 'ea_set /lib/modules/bcmdhd4389.ko security.selinux "u:object_r:vendor_kernel_modules:s0"' $IMG
debugfs -w -R "sif /lib/modules/bcmdhd4389.ko mode 0100755" $IMG
e2fsck -fn $IMG
```

Важно: после `debugfs write` обязательно вернуть SELinux-метку
`u:object_r:vendor_kernel_modules:s0` (35 байт) и режим `0755`, иначе
`modprobe` не загрузит модуль (`unlabeled`, Wi-Fi disabled).

Результат:

| | |
|---|---|
| образ | `C:\Temp\opencode\img\vendor_dlkm_scanreject.img` |
| размер | 83 886 080 (80 МБ) |
| sha256 | `b528bec3f7001e67ebf6ed23d48f2f67b6eb828f73a5d258112194cd869a2613` |
| ko внутри | `4519f558…`, label `vendor_kernel_modules:s0`, mode 0755 |
| e2fsck | чисто, 355/368 inode |

## Прошивка (raw, из recovery)

`fastbootd` не умеет писать `vendor_dlkm` — только raw по экстентам `super`.

```bash
adb push C:\Temp\opencode\img\vendor_dlkm_scanreject.img /sdcard/vendor_dlkm.img
adb reboot recovery
# в recovery:
lptools resize vendor_dlkm_a 83886080
dd if=/dev/block/by-name/super of=/tmp/super_head.bin bs=512 count=512
# вытащить super_head.bin на хост, затем:
python C:\Temp\opencode\work\mkraw.py --super super_head.bin --part vendor_dlkm_a --image vendor_dlkm.img
# выполнить dd-команды из mkraw.py, затем readback:
# ВАЖНО: в readback не должно быть of=/dev/null, иначе в sha уходит пустота
{ dd if=/dev/block/sda30 bs=512 skip=10350992 count=93488 2>/dev/null; \
  dd if=/dev/block/sda30 bs=512 skip=10483008 count=16 2>/dev/null; \
  dd if=/dev/block/sda30 bs=512 skip=10444480 count=38528 2>/dev/null; \
  dd if=/dev/block/sda30 bs=512 skip=10483024 count=31808 2>/dev/null; } | sha256sum
# ожидаем b528bec3f7001e67ebf6ed23d48f2f67b6eb828f73a5d258112194cd869a2613
```

`mkraw.py` — источник истины по `seek/count`: раскладка могла измениться.

## После загрузки

```bash
sha256sum /vendor_dlkm/lib/modules/bcmdhd4389.ko   # 4519f558…
lsmod | grep bcmdhd4389
cmd wifi status | grep "is connected"
```

Проверка эффекта: 20 с монитора на ch2 — все кадры на 2417 МГц,
`dmesg | grep -c "scan rejected"` > 0.

## Откат

Тем же raw-способом вернуть `vendor_dlkm_final.img` (`30316822…`).
`boot`, `vendor_kernel_boot`, `system_dlkm` не трогаются.

## Статус

* Образ **прошит** raw-записью по 4 экстентам, readback совпал
  (`b528bec3…`).
* После загрузки: `/vendor_dlkm/lib/modules/bcmdhd4389.ko` = `4519f558…`,
  `lsmod` показывает `bcmdhd4389`, `Dongle trap` = 0, Wi-Fi ассоциируется.
* Чистая загрузка, dwell 20 с на ch2: **852/852 кадра на 2417 МГц**,
  **22 отклонённых скана**. До патча было 49 на 2417 и 3214 на других.
* Откат: raw-образ `vendor_dlkm_before.img` (`77ed8a63…`) — точный дамп
  раздела до прошивки.
