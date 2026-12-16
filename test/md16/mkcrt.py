#!/usr/bin/env python3
"""mkcrt.py - build md16test.crt and md16bad.crt (Magic Desk 16K, CRT type 85, 2 MB).

  xa -o test.bin test.a65 && xa -o boot.bin boot.a65 && python3 mkcrt.py

Bank 0 = boot.bin (CBM80 autostart, copies test.bin to $C000), bank n (1..127)
= pattern (y + 3*p + 5*n) & $FF. md16bad.crt - bank 100 with the contents of bank 99."""
import struct
boot = open('boot.bin', 'rb').read()
hdr = bytearray(64)
hdr[0:16] = b'C64 CARTRIDGE   '
hdr[16:20] = struct.pack('>I', 64)
hdr[20:22] = b'\x01\x00'
hdr[22:24] = struct.pack('>H', 85)          # Magic Desk 16K, EXROM 0 / GAME 0
hdr[32:46] = b'MD16 BANK TEST'
out = bytearray(hdr)
for n in range(128):
    data = boot + bytes(16384 - len(boot)) if n == 0 else \
        bytes(((o & 255) + 3 * (o >> 8) + 5 * n) & 255 for o in range(16384))
    out += b'CHIP' + struct.pack('>IHHHH', 16 + 16384, 0, n, 0x8000, 16384) + data
open('md16test.crt', 'wb').write(out)
bad = bytearray(out)
off = lambda n: 64 + n * (16 + 16384) + 16
bad[off(100):off(100) + 16384] = bad[off(99):off(99) + 16384]
open('md16bad.crt', 'wb').write(bad)
