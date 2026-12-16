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

## hle – firmware in VICE (high-level emulation)

Scripts that run the firmware library (`firmware/hle`) in a headless VICE with the
KFF2 cartridge (see `firmware/hle/README.md`). Each builds the library, links its own
`x64sc-kff2`, builds an SD card image (FAT32) with mtools and works in a temporary
folder. Start them from anywhere:

    VICEBUILD=~/build-aio VICESRC=~/vice-lre-simlink/vice test/hle/vice-reu.sh

Needs: mkfs.fat, mtools, python3, petcat and c1541 of the VICE build, xa.

The runs are reproducible: `-seed 1`, keys only at fixed points (monitor
checkpoints at the return of `waitRelease()` in the launcher), no other
monitor access, each case runs twice and both screens must be equal.

| Script | Checks | Expected |
|---|---|---|
| `vice-reu.sh` | REU commands on a synthetic G64: R-L, R-I, R-S, `63,FILE EXISTS`, `62,FILE NOT FOUND`, `31,SYNTAX ERROR`; aligned G64 unchanged over R-L/R-S; without and with drive wobble | `REU commands OK` |
| `vice-d64.sh` | D64 <-> G64 in the REU (35/40 tracks, error table); c1541 reads the G64 back | `D64 test OK`: QO.D64 = Q.D64, VO.D64 = V.D64, error table reproduced (c1541 does not check header checksums, so error 27 is not seen), no EO.D64 (`75,G64 NOT CONVERTIBLE`) |
| `vice-launcher.sh` | F3 utility menu from a KFFU table, start with bus test; device numbers with VICE drive 8 on/off | `Launcher OK`, additional device 9 (drive 8 on) or 8 (off) |
| `vice-api.sh` | Utility API with apitest: U (clock, folder, file), F, M, O (program start) from the menu, in the root and in a folder | `API test OK`: files, clock values and FAT time stamps 16.12.2026 12:00, path in the messages |
| `vice-no-utility.sh` | REU commands without g64conv.r.arm: R-L of a D64 and R-G answer 31 like an unknown command, R-L of a REU image works | `Without utility OK` |
| `vice-reu-keep.sh` | REU content after a change of tool via the launcher (ra/rb from `/utilities`), autoload off/on | runs equal; screens `WRONG BYTES 0` (no autoload) and `WRONG BYTES 1020` (autoload: *Cancel* in "Unsaved changes" clears the dirty flag, the restart loads AUTO.REU again) |

`hosttest.c` is the smoke test of `make -C firmware/hle test` (dummy host, no VICE).

## rfdc – RFDC in VICE

RFDC (see `../rfdc/README.md`) with a true drive emulation 1541 on 8 and a 1 MB REU, with
or without the KFF2 firmware (HLE). The scripts build RFDC (`rfdc/build.sh`, fixed
`STAMP`) into the work folder and take the key checkpoints from its label files. Same
environment as `hle`; a run takes one to three minutes.

| Script | Checks | Expected |
|---|---|---|
| `copy-test.sh <case>` | Copy of a random-data source disk (ID Q9). Cases `empty` (unformatted target), `other` (other ID), `quick` (key F), `same` (same ID, headers kept), `image` (key I, REU of a previous run, same `WORK`); with `KFF2=1` also `save` (S after the copy), `early` (S before writing), `load` (I, missing name, then TEST.G64 from /RFDC) | `RFDC copy <case> OK`: target = source (683 sectors), with KFF2 also the G64 in the REU and /RFDC/RFDC_SOURCE.D64 |
| `kff2-write.sh <r\|a>` | Write job from the file options (SHIFT+RETURN on TEST.G64, or `IMG=` a D64/G64): RETURN (write with format and verify) or abort | `Write job OK`: target = source (r) or unchanged (a), back in the KFF2 menu |
| `kff2-devices.sh` | rfdc-format.prg from F3 finds KFF2 and 1541: 1541 on 8, 1541 on 9 with 8 off, no 1541 | `Devices OK` with the three expected lines |

`common.sh` holds the shared parts (build, test disks, labels), `d64g64.py` builds a G64
with the ID in the headers (c1541 leaves them empty), `g64compare.py` compares a G64 with a
D64 (also 40 tracks).

## Further checks without own test program

- F5 shows the device numbers, e.g. `12+9` with a drive on 8 and `12+8` after switching
  it off (no restart needed).
- *Sort directory* (dirsort.arm, loaded when needed) sorts a large folder.
- RFDC (see `../rfdc/MANUAL.md`): copy from F3, save as D64 (40 tracks), *Write to disk
  (RFDC)* from the file options of a D64; the written disk boots.
- Firmware update from the new firmware back to an older one and forward again.
