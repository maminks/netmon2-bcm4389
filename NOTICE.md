# Third-party notices

## nexmon

Toolchain, patching approach, patch templates and the structure definitions
used to derive offsets come from the nexmon project:

* https://github.com/seemoo-lab/nexmon
* Copyright (c) 2016-2023 Seemoo Lab, TU Darmstadt
* License: GNU GPL v3

This repository's patch code is distributed under GPL-3.0 accordingly.

## Vendor firmware

`build/input/*.bin` are Broadcom/Infineon/Synaptics Wi-Fi firmware images taken
from consumer devices (Pixel 7 Pro, and a 20.101.43 monitor build of the same
chip). They are included **only** so that the build can be reproduced offline,
following the same practice as the nexmon repository. All rights remain with
their owners. If you are a rights holder and want them removed, open an issue.

## Android kernel driver

`driver/netmon2_driver.patch` applies to the GPL-2.0 licensed `bcmdhd`
driver from the Android kernel (`private/google-modules/wlan/bcm4389`).
