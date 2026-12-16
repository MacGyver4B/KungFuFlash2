#!/usr/bin/env python3
"""mkutil.py <elf> <bin> <out.arm> - finish a utility image (utility_api.h).

- size in the header: image incl. bss (symbol __util_end); the loader clears
  the bss, the binary from objcopy ends before it
- relocations: every 32-bit word that holds an absolute address inside the
  image (R_ARM_ABS32 from the relocations kept by the linker, -Wl,-q; the
  code is built with -mword-relocations, so there are no MOVW/MOVT pairs).
  Their offsets follow the image in the file; the loader adds the difference
  between load and link address.
- CRC-32 over the image as linked (bss as zeros) with the CRC field = 0."""
import struct, subprocess, sys, zlib

R_ARM_ABS32 = 2
PC_RELATIVE = {3, 10, 28, 29, 30, 42, 102}  # REL32, THM_CALL, CALL, JUMP24, THM_JUMP24, PREL31, THM_JUMP11
SHN_ABS = 0xfff1
HEAD_SIZE, HEAD_CRC, HEAD_RELOCS = 12, 16, 20

elf_name, bin_name, out_name = sys.argv[1:4]
elf = open(elf_name, "rb").read()
data = bytearray(open(bin_name, "rb").read())

magic, api, ver, link = struct.unpack_from("<IHHI", data, 0)
if magic != 0x5546464b:
    sys.exit("no KFFU header at the start of the image")

syms = {}
for line in subprocess.check_output(["arm-none-eabi-nm", elf_name], text=True).splitlines():
    p = line.split()
    if len(p) == 3:
        syms[p[2]] = int(p[0], 16)
size = syms["__util_end"] - link
if size < len(data):
    sys.exit("size %d smaller than binary %d" % (size, len(data)))

# ELF32 section headers
shoff, = struct.unpack_from("<I", elf, 0x20)
shentsize, shnum = struct.unpack_from("<HH", elf, 0x2e)
secs = [struct.unpack_from("<IIIIIIIIII", elf, shoff + i * shentsize) for i in range(shnum)]
# name type flags addr offset size link info align entsize

relocs = set()
for s in secs:
    if s[1] != 9:                       # SHT_REL
        continue
    symtab = secs[s[6]]
    for i in range(s[5] // 8):
        r_offset, r_info = struct.unpack_from("<II", elf, s[4] + i * 8)
        rtype, rsym = r_info & 0xff, r_info >> 8
        if rtype in PC_RELATIVE or rtype == 0:
            continue
        if rtype != R_ARM_ABS32:
            sys.exit("relocation type %d at %08X not supported (build with -mword-relocations)"
                     % (rtype, r_offset))
        st_shndx, = struct.unpack_from("<H", elf, symtab[4] + rsym * 16 + 14)
        if st_shndx == SHN_ABS:         # absolute value, not an address in the image
            continue
        off = r_offset - link
        if off < 0 or off > size - 4 or off & 3:
            sys.exit("relocation at %08X outside the image or unaligned" % r_offset)
        if off >= len(data):
            sys.exit("relocation at %08X in the bss" % r_offset)
        relocs.add(off)
relocs = sorted(relocs)

struct.pack_into("<I", data, HEAD_SIZE, size)
struct.pack_into("<I", data, HEAD_RELOCS, len(relocs))
struct.pack_into("<I", data, HEAD_CRC, 0)
crc = zlib.crc32(bytes(data) + bytes(size - len(data))) & 0xffffffff
struct.pack_into("<I", data, HEAD_CRC, crc)
open(out_name, "wb").write(bytes(data) + b"".join(struct.pack("<I", o) for o in relocs))
print("%s: size %d (file %d), %d relocations, CRC %08X"
      % (out_name, size, len(data) + 4 * len(relocs), len(relocs), crc))
