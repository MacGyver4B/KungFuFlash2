# Kung Fu Flash 2 high-level emulation (HLE) for VICE
#
# Builds libkff2hle.a: the firmware for the host, with the hardware layer
# replaced (see kff2hle-api.h). Needs the launcher binary (cc65).
#
#   make            build build/libkff2hle.a
#   make test       build and run a smoke test with a dummy host
#   make clean

version ?= 2.XX

CC      ?= gcc
AR      ?= ar
OBJCOPY ?= objcopy

BUILD_DIR    = build
LAUNCHER_DIR = ../../launcher/
LAUNCHER     = $(LAUNCHER_DIR)build/KungFuLauncher_v$(version).bin

CFLAGS  = -O2 -g -fPIC -std=gnu11 -Wall -Wno-unused-function \
          -Wno-unused-variable -Wno-unused-but-set-variable \
          -DKFF2HLE -DKFF_VER='"$(version)"' -DVERB=3 \
          -I. -I.. -I../fatfs -I../cartridges -I../stm32h7b0xx

LIB = $(BUILD_DIR)/libkff2hle.a

all: $(LIB)

$(BUILD_DIR):
	mkdir -p $@

# The firmware as one translation unit. Its .data/.bss get own section names
# so kff2hle_lib.c can reset them on a firmware restart. The persistent buffers
# (.uninit/.sram) become NOBITS so they do not take space in the library
$(BUILD_DIR)/firmware_hle.o: firmware_hle.c hle_hal.c hle_cartridge.c \
                             kff2hle-api.h $(wildcard ../*.c ../*.h) | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@.tmp
	keep=$$(objdump -h $@.tmp | awk '{print $$2}' | grep -E '^\.(uninit|sram)' | \
	       sed 's/.*/--rename-section &=kff2hle_keep,alloc/'); \
	$(OBJCOPY) \
	    --rename-section .data=kff2hle_data,alloc,load,data,contents \
	    --rename-section .data.rel.local=kff2hle_data,alloc,load,data,contents \
	    --rename-section .data.rel=kff2hle_data,alloc,load,data,contents \
	    --rename-section .bss=kff2hle_bss,alloc \
	    $$keep $@.tmp $@
	rm -f $@.tmp

# Utilities (utility_api.h) - on the KFF2 loaded from /utilities into the SRD
# SRAM, here built for the host and linked in (hle_utilities.c). apitest is
# the test utility of test/apitest
$(BUILD_DIR)/util_g64conv.o: ../utilities/g64conv/g64conv.c ../utility_api.h ../rfdc_layout.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/util_dirsort.o: ../utilities/dirsort/dirsort.c ../fatfs/fatsort.c ../utility_api.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/util_apitest.o: ../../test/apitest/apitest.c ../utility_api.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/kff2hle_lib.o: kff2hle_lib.c kff2hle-api.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/launcher_bin.c: $(LAUNCHER) | $(BUILD_DIR)
	echo '#include <stdint.h>' > $@
	echo 'const uint8_t kff2hle_launcher_bin[] = {' >> $@
	od -An -v -tx1 $< | sed 's/ \([0-9a-f][0-9a-f]\)/0x\1,/g' >> $@
	echo '};' >> $@

$(BUILD_DIR)/launcher_bin.o: $(BUILD_DIR)/launcher_bin.c
	$(CC) $(CFLAGS) -c $< -o $@

$(LAUNCHER): $(wildcard $(LAUNCHER_DIR)*)
	$(MAKE) -C $(LAUNCHER_DIR) version=$(version)

$(LIB): $(BUILD_DIR)/firmware_hle.o $(BUILD_DIR)/kff2hle_lib.o $(BUILD_DIR)/launcher_bin.o \
       $(BUILD_DIR)/util_g64conv.o $(BUILD_DIR)/util_dirsort.o $(BUILD_DIR)/util_apitest.o
	rm -f $@
	$(AR) rcs $@ $^

# Smoke test with a dummy host and an empty FAT32 SD card image
$(BUILD_DIR)/hosttest: ../../test/hle/hosttest.c $(LIB)
	$(CC) $(CFLAGS) -o $@ $< $(LIB)

$(BUILD_DIR)/sd.img: | $(BUILD_DIR)
	rm -f $@
	mkfs.fat -C -F 32 $@ 65536 >/dev/null

test: $(BUILD_DIR)/hosttest $(BUILD_DIR)/sd.img
	$(BUILD_DIR)/hosttest $(BUILD_DIR)/sd.img

clean:
	rm -rf $(BUILD_DIR)

.PHONY: all test clean
