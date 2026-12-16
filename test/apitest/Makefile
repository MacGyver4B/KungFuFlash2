# apitest.arm - test utility for the utility API (all item types and services).
# make -> $(OUT)/apitest.arm (default /tmp/kff2-test), copy it to /utilities.

FW      = ../../firmware
UT      = $(FW)/utilities
OUT    ?= /tmp/kff2-test
PREFIX  = arm-none-eabi-
CC      = $(PREFIX)gcc
CP      = $(PREFIX)objcopy
MCU     = -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard
CFLAGS  = $(MCU) -Os -Wall -ffreestanding -fno-common -fdata-sections -mword-relocations \
          -ffunction-sections -Wno-unused-function -I$(FW) -I$(FW)/fatfs \
          -I$(FW)/stm32h7b0xx -I$(FW)/stm32h7b0xx/cmsis -DSTM32H7xx -DSTM32H7B0xx
LDFLAGS = $(MCU) -nostdlib -nostartfiles -Wl,--gc-sections -Wl,-q \
          -Wl,--defsym=UTIL_ADDR=0x38000000 -Wl,--defsym=UTIL_SIZE=0x8000

$(OUT)/apitest.arm: apitest.c $(FW)/utility_api.h $(UT)/utility.ld $(UT)/mkutil.py
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -c apitest.c -o $(OUT)/apitest.o
	$(CC) $(LDFLAGS) -Wl,--undefined=util_header_apitest -T $(UT)/utility.ld \
	    $(OUT)/apitest.o -lgcc -o $(OUT)/apitest.elf
	$(CP) -O binary -j .image $(OUT)/apitest.elf $(OUT)/apitest.bin
	python3 $(UT)/mkutil.py $(OUT)/apitest.elf $(OUT)/apitest.bin $@

clean:
	rm -rf $(OUT)

.PHONY: clean
