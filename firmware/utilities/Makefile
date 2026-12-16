# Utilities (utility_api.h) - ARM images for /utilities on the SD card.
# make -> build/g64conv.r.arm (resident), build/dirsort.arm (loaded when needed)
# All are linked to UTIL_SRD_BASE and relocated by the loader (mkutil.py).

PREFIX  = arm-none-eabi-
CC      = $(PREFIX)gcc
CP      = $(PREFIX)objcopy
SZ      = $(PREFIX)size
BUILD   = build

MCU     = -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard
CFLAGS  = $(MCU) -Os -Wall -ffreestanding -fno-common -fdata-sections -mword-relocations \
          -ffunction-sections -Wno-unused-function -I.. -I../fatfs \
          -I../stm32h7b0xx -I../stm32h7b0xx/cmsis -DSTM32H7xx -DSTM32H7B0xx
LDFLAGS = $(MCU) -nostdlib -nostartfiles -Wl,--gc-sections -Wl,-q \
          -Wl,--defsym=UTIL_ADDR=0x38000000 -Wl,--defsym=UTIL_SIZE=0x8000

all: $(BUILD)/g64conv.r.arm $(BUILD)/dirsort.arm

$(BUILD):
	@mkdir -p $@

# g64conv - resident (the firmware calls it for R-L, R-S, RFDC)
$(BUILD)/g64conv.elf: g64conv/g64conv.c ../runtime.c ../utility_api.h ../rfdc_layout.h utility.ld | $(BUILD)
	$(CC) $(CFLAGS) -c g64conv/g64conv.c -o $(BUILD)/g64conv.o
	$(CC) $(LDFLAGS) -Wl,--undefined=util_header_g64conv \
	    -T utility.ld $(BUILD)/g64conv.o -lgcc -o $@
	@$(SZ) $@

# dirsort - loaded when needed (fatsort.c, FatFs via UTIL_FAT)
$(BUILD)/dirsort.elf: dirsort/dirsort.c ../runtime.c ../fatfs/fatsort.c ../fatfs/fatfs.h ../utility_api.h utility.ld | $(BUILD)
	$(CC) $(CFLAGS) -c dirsort/dirsort.c -o $(BUILD)/dirsort.o
	$(CC) $(LDFLAGS) -Wl,--undefined=util_header_dirsort \
	    -T utility.ld $(BUILD)/dirsort.o -lgcc -o $@
	@$(SZ) $@

# Image for the SD card: the .image section as binary, then size, relocations
# and CRC (mkutil.py)
ARM = $(CP) -O binary -j .image $< $(basename $@).bin && \
      python3 mkutil.py $< $(basename $@).bin $@

$(BUILD)/g64conv.r.arm: $(BUILD)/g64conv.elf mkutil.py
	$(ARM)

$(BUILD)/dirsort.arm: $(BUILD)/dirsort.elf mkutil.py
	$(ARM)

clean:
	rm -rf $(BUILD)
