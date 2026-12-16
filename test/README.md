# Tests

Test programs and data to check the functions added in this branch on a real KFF2.
Results of the last run are listed with each test. Build outputs go to `/tmp`, never
into the source tree.

## md16 – Magic Desk 16K over 1 MB (CRT type 85)

`md16test.crt` (2 MB, 128 banks) checks the bank switching including the reloading of
banks from the SD card: bank 0 starts a test program, banks 1-127 hold a pattern that
identifies the bank. Pass 1 checks banks 1..127, pass 2 127..1, pass 3 400 random banks
(~330 reloads). `md16bad.crt` is the same with bank 100 holding the contents of bank 99.

- Start `md16test.crt` from the SD card. Expected: `ALL BANKS OK (3 PASSES, 654 BANKS)`.
- Start `md16bad.crt`. Expected: `PASS 1 BANK $64 BAD, GOT BANK $63` (the test finds errors).

Rebuild: `xa -o test.bin test.a65 && xa -o boot.bin boot.a65 && python3 mkcrt.py`.

## reu – REU commands (R-I, R-L, R-S)

`reutest.prg` sends the REU commands to the drive emulation and prints each answer.
Copy `reutest.prg` and `t.d64` into one folder, start `reutest.prg` with RETURN (drive
emulation on). Expected status numbers (first run, REU enabled):

| Command | Answer |
|---|---|
| `R-I` | `00,KFF2,<version>,1,1024,...` |
| `R-L:T.D64` | `00, OK` (D64 converted to G64 in the REU) |
| `R-I` | as above, now with the G64 length and `T.D64` as connected image |
| `R-S:OUT.D64` | `00, OK` |
| `R-S:OUT.D64` | `63,FILE EXISTS` |
| `R-S:@OUT.D64` | `00, OK` |
| `R-S:/RTEST/OUT.G64` | `00, OK` (folder created) |
| `R-L:NIX.D64` | `62,FILE NOT FOUND` |
| `R-Z` | `31,SYNTAX ERROR` |
| `R-S` | `00, OK` (saved back to the connected image) |
| `R-I` | connected image `/RTEST/OUT.G64` |

In later runs `OUT.D64` and `/RTEST/OUT.G64` exist already (`63,FILE EXISTS`). The
first line shows the device the program was loaded from (the additional device 8-11).
The listing is `reutest.bas` (`petcat -w2 -o reutest.prg -- reutest.bas`).

## kffu – KFFU tables of C64 programs

Copy `kffutest.prg` to `/utilities`. Expected in the utility menu (F3): `KFFU TEST`
next to the other entries, no entry `... MUST NOT APPEAR`; the file options
(SHIFT+RETURN) of a D64 show no `KFFU F - MUST NOT APPEAR`. `KFFU TEST` starts the program:
`KFFU TEST OK, DEVICE n` with n = the additional device (8 without a drive on 8).

## apitest – utility API (all item types and services)

`make` builds `/tmp/kff2-test/apitest.arm`; copy it to `/utilities`, together with the
utilities of the same firmware (`g64conv.r.arm`, `dirsort.arm`). In a folder of your choice
put a copy of a D64 as `test.xyz` and a copy of `kffutest.prg` as `test.tst`.

1. F3, *API test: clock+folder* – first time `Clock was not set, set now`, then
   `Clock was set` with the seconds running on (also after going back to the menu);
   `Folder /apitest: ok`, `File /apitest/time.txt: ok`.
2. SHIFT+RETURN on a D64 or PRG – *API test: file option* shows path and file name.
3. RETURN on `test.xyz` – `test.d64` is created in the same folder and opened ('M').
4. RETURN on `test.tst` – copied to `APITEST.PRG` and started: `KFFU TEST OK, DEVICE n` ('O').
5. On the PC: `time.txt`, `test.d64`, `APITEST.PRG` carry the date and time of the clock
   (16.12.2026 after 12:00); `m.txt`/`o.txt` contain the clock state when 'M'/'O' ran.
   Without battery the clock is lost when the C64 is switched off – then files get
   1 January 2025 until the clock is set again.

## Further checks without own test program

- F5 shows the device numbers, e.g. `12+9` with a drive on 8 and `12+8` after switching
  it off (no restart needed).
- *Sort directory* (dirsort.arm, loaded when needed) sorts a large folder.
- RFDC (see `../rfdc/MANUAL.md`): copy from F3, save as D64 (40 tracks), *Write to disk
  (RFDC)* from the file options of a D64; the written disk boots.
- Firmware update from the new firmware back to an older one and forward again.
