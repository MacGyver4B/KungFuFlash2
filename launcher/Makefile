# do not remove intermediate targets
.SECONDARY:

ifndef version
version := 2.XX
endif

name := KungFuLauncher_v$(version)

ld_config := ld.crt.cfg

obj :=
obj += build/main.o
obj += build/base.o
obj += build/screen.o
obj += build/dir.o
obj += build/kff_data.o
obj += build/disk.o
obj += build/ef3usb_loader.o
obj += build/launcher_asm.o

inc      := .
inc      += ../3rd_party/libef3usb/src

libef3usb := ../3rd_party/libef3usb/libef3usb.lib

INCLUDE  := $(addprefix -I,$(inc))
DEFINE   := -DKFF_VER=\"${version}\"

.PHONY: all
all: build/$(name).bin

###############################################################################
# Poor men's dependencies: Let all files depend from all header files
#
headers := $(wildcard *.h)

build/%.s: %.c $(headers) | build
	cc65 -t c64 -T -O --static-locals -g $(INCLUDE) $(DEFINE) -o $@ $<

###############################################################################
build/%.o: build/%.s | build
	ca65 -t c64 -g $(INCLUDE) -o $@ $<

###############################################################################
build/%.o: %.s | build
	ca65 -t c64 -g $(INCLUDE) -o $@ $<

###############################################################################
#
$(libef3usb): force
	@$(MAKE) -C $(dir $@)

.PHONY: force
force:

###############################################################################
# main.c shows KFF_VER - rebuild it when the version changes (the define alone
# is not seen by make, so every launcher stayed at the first version built).
# build/version.txt is rewritten only when the version differs (.SECONDARY makes
# a missing stamp file not count, so it is kept up to date while parsing).
$(shell mkdir -p build; [ "`cat build/version.txt 2>/dev/null`" = "$(version)" ] || echo "$(version)" > build/version.txt)

build/main.s build/main.o: build/version.txt

###############################################################################
build:
	@mkdir -p $@

build/$(name).bin: build/crt0.crt.o $(obj) $(ld_config) $(libef3usb)
	ld65 -o $@ -Ln $@.lbl -m $@.map -C $(ld_config) build/crt0.crt.o $(obj) \
		--lib  $(libef3usb) \
		-L /usr/local/lib/cc65/lib --lib c64.lib
	@cat $@.map | grep -e "^Name\|^CODE\|^DATA\|^BSS\|^RODATA\|^ONCE\|^INIT\|^EAPI"

.PHONY: clean
clean:
	rm -rf build
	@-$(MAKE) -C $(dir $(libef3usb)) clean
