# netmon2 — сборка прошивок (BCM4389c1, fw 20.101.91)
#
#   make          собрать chan + inject и сверить sha256
#   make chan     final2 -> chan
#   make inject   chan + blob -> inject (release + debug)
#   make verify   сверка с expected.sha256
#   make clean

PY      ?= python3
GCC     ?= $(firstword $(wildcard /home/kali/nexmon/buildtools/gcc-arm-none-eabi-5_4-2016q2-linux-x86/bin/arm-none-eabi-gcc) $(shell command -v arm-none-eabi-gcc 2>/dev/null))
LD      ?= $(GCC:gcc=ld)
OBJCOPY ?= $(GCC:gcc=objcopy)

IN      := input
OUT     := out
SRC     := src

.PHONY: all chan inject verify clean check-gcc

all: chan inject verify

check-gcc:
	@test -n "$(GCC)" -a -x "$(GCC)" || \
	  (echo "ERROR: arm-none-eabi-gcc not found. Set GCC=/path/to/arm-none-eabi-gcc"; exit 1)

$(OUT):
	@mkdir -p $(OUT)

chan: $(OUT)
	@$(PY) tools/patch_chan.py $(IN)/fw_native_final2.bin $(OUT)/fw_native_chan.bin

blob_rel.bin: check-gcc $(OUT)
	@$(GCC) -mthumb -march=armv7-a -Os -ffreestanding -fno-builtin -fno-stack-protector \
	  -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-common -nostdlib \
	  -T $(SRC)/inject/link.ld -o $(OUT)/blob_rel.elf $(SRC)/inject/inject_hook_rel.c
	@$(OBJCOPY) -O binary $(OUT)/blob_rel.elf $(OUT)/blob_rel.bin
	@echo "blob_rel: $$(stat -c%s $(OUT)/blob_rel.bin) bytes"

blob_dbg.bin: check-gcc $(OUT)
	@$(GCC) -mthumb -march=armv7-a -Os -ffreestanding -fno-builtin -fno-stack-protector \
	  -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-common -nostdlib \
	  -T $(SRC)/inject/link.ld -o $(OUT)/blob_dbg.elf $(SRC)/inject/inject_hook_dbg.c
	@$(OBJCOPY) -O binary $(OUT)/blob_dbg.elf $(OUT)/blob_dbg.bin
	@echo "blob_dbg: $$(stat -c%s $(OUT)/blob_dbg.bin) bytes"

inject: chan blob_rel.bin blob_dbg.bin
	@$(PY) tools/patch_inject.py $(OUT)/fw_native_chan.bin $(OUT)/blob_rel.bin $(OUT)/fw_native_inject.bin
	@$(PY) tools/patch_inject.py $(OUT)/fw_native_chan.bin $(OUT)/blob_dbg.bin $(OUT)/fw_native_inject_v2.bin

verify:
	@cd $(OUT) && sha256sum -c ../expected.sha256

clean:
	@rm -rf $(OUT)
