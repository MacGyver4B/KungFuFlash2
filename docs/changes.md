# Changes on top of `enhanced` (2.07)

Base: r107sl/KungFuFlash2 `enhanced`, `2ad5f3d` (2.07). The changes are described below in
14 parts; the first 13 are the first series of commits (2.a7), each one builds on its own
and passes the check of the firmware update path. Later commits (D81 images, device
settings, `FLASH_CODE`, SD card over USB) are folded into the part they belong to or added
as part 14. Parts 12 and 13 do not change the firmware. Our builds are numbered
`2.{letter}{base}` (2.a7 = first build on 2.07); for a release in the main line we suggest
**2.50** (at least 2.10).

Part 14 (SD card over USB) is also in Holger's release v2.07+1 (24.12.2026), together with
new copyright headers; everything else is only on this branch.

## Overview

ITCM = sum of the sections in the ITCM (64 KB), measured after each commit.

| # | Commit | ITCM |
|---|---|---|
| – | base `enhanced` | 56 686 B |
| 1 | Launcher: rebuild main.c when the version changes | 56 686 B |
| 2 | Launcher: read a directory also after a message | 56 686 B |
| 3 | Real-time clock and FatFs time stamps | 56 994 B |
| 4 | Utilities in the SRD SRAM (utility API), dirsort.arm | 58 726 B |
| 5 | Menu and loader code from flash | 48 026 B |
| 6 | crt_swap: bank table set up at start-up | 48 034 B |
| 7 | D64 swap list in the AHB SRAM (DTCM −2 048 B) | 48 034 B |
| 8 | REU commands R-I, R-L, R-S; G64/D64 in the REU | 48 610 B |
| 9 | Drive on a permanent ID 12–30 plus a secondary ID 8–11 (auto or fixed) | 48 754 B |
| 10 | Utility menu entries from C64 programs (KFFU table) | 48 706 B |
| 11 | RFDC support: R-G, R-A, R-N, R-M; write an image from the file options | 49 010 B |
| 12 | RFDC sources (`rfdc/`) | – |
| 13 | Test programs and data (`test/`) | – |
| 14 | SD card access from the PC over USB (`ef3usb` put/get/dir) | not measured |

Free ITCM: 8.6 KB → 16.1 KB (after part 13).

## Known limits

- Tested on one KFF2 in a PAL C64. NTSC, other C64 models and other SD cards are untested.
- Commit 5 moves code to flash that runs while the launcher handler is active or the C64
  interface is off, never during a cartridge handler. No timing problem was seen; only
  tests rule it out.
- The check of the update path (commit 5) is a static check of the call graph; calls
  through function pointers would not be seen (there are none in the update path).
- The clock runs from the 25 MHz HSE; whether a 32.768 kHz crystal is fitted was not
  checked. Without a battery the clock is lost at power-off (intended).
- Utilities: all item types and services are tested with a test utility (`test/apitest`),
  not yet with real applications.
- `M` items (filter before mounting) work only from the menu, not from the drive emulation
  (`CD`). A G64 is a REU image (RETURN loads it into the REU), so `M` does not apply to it.
- Magic Desk 16K: tested with a 2 MB test CRT (`test/md16`) and the start of a real 2 MB
  CRT, not with longer play.

## Commit details

### 1 – Launcher version

`launcher/Makefile` rewrites `build/version.txt` only when the version changes, and
`main.c` depends on it. Before, the launcher kept showing the old version after
`make version=…`.

### 2 – Launcher: directory after a message

The menu loop of the launcher knew `CMD_READ_DIR` only while it ran. After a message
(`CMD_MESSAGE` and similar are handled outside the loop) a following directory ended in
"Unexpected command: 9". Now `CMD_READ_DIR` brings the launcher back into the menu loop,
so the firmware or a utility can show a message and continue in the menu.

### 3 – Real-time clock

The RTC runs from the 25 MHz HSE (÷ 50, prescaler 125 × 4000 = 1 Hz). It keeps running
over a firmware restart while the C64 is on. `RCC_CFGR` (with the HSE divider) is reset
with the CPU, so `rtc_init()` runs right after the system clock is set up.
`get_fattime()` (`FF_FS_NORTC 0`) returns the clock once it is set (`RTC_ICSR_INITS`),
otherwise 1 January 2025 as before. The clock is set through the utility services.
ITCM +308 B: `rtc_get` and `get_fattime` stay in the ITCM because FatFs also writes from
the drive emulation.

### 4 – Utilities in the SRD SRAM

Rarely used functions become separate ARM images (`*.arm` in `/utilities`) that run in the
otherwise unused SRD SRAM (32 KB at 0x38000000). Interface: `firmware/utility_api.h`
(`UTIL_API_VERSION 2`; version 1 was a prototype and is refused).

- A file name ending in `.r.arm` marks a resident utility: loaded at start-up, packed from
  the start of the SRD SRAM. All others are loaded into the rest when needed, one at a
  time. Renaming the file changes this; there are no fixed addresses.
- Every utility is linked to `UTIL_SRD_BASE` and carries the list of its words with
  absolute addresses (`mkutil.py` from the linker relocations, `-mword-relocations`); the
  loader adds the offset to the load address.
- Checked when loading: magic, API version, size, item table, CRC-32, relocations. A
  missing or broken utility only disables its items.
- Items (same types as the KFFU table of C64 programs): `U` utility menu (F3), `F` file
  options for given extensions, `O` RETURN on a file the firmware does not open itself,
  `M` before mounting a disk image or unknown file from the menu (the utility may create a
  converted copy in the same folder, which is used from then on). For the menus the
  firmware reads only the header and item table of each file.
- An entry gets the current directory of the menu (`cfg_file.path`); afterwards the
  firmware saves the menu state, so the menu comes back in the same folder.
- Services: C64 dialogs, log, timer, back to the menu, two work buffers (64 KB each),
  files, create a folder, clock, start a C64 program instead of returning to the menu.
  New services are only appended; the firmware accepts utilities with the same or an
  older API version.
- First user: directory sorting (`fatsort.c` of KFF 1.55, unchanged) as `dirsort.arm`.

ITCM +1 732 B (the loader moves to flash with commit 5). Build: `make -C firmware/utilities`.

### 5 – Menu and loader code from flash

About 50 time-uncritical functions (SD browser, loading CRT/PRG/D64/T64, configuration,
diagnostic output, option menus, utility loader and menus, setting the clock, `f_mkdir`)
are marked `FLASH_CODE` (`common.h`) and run from flash; startup code, `SystemInit` and
`f_mkdir` are listed in `STM32H7B0VBTx_FLASH.ld`. After linking, `check_flash_code.py`
writes the overview to `build/flash_code.txt` (function, source line, bytes in flash or
"inlined"). Bus handlers, drive emulation, FatFs, SD driver and USB stay in the ITCM.

**Firmware update:** the update erases and writes the flash. Everything that runs from the
erase until the restart must be in the ITCM (`sd_handle_select` with the inlined
`upd_program`, `save_cfg`, `restart_to_menu`, `led_toggle`, `flash_*`).
`firmware/check_flash_code.py` checks this after linking and `make` fails otherwise
(counter check: `sd_handle_select` moved to flash on purpose → build fails).

**Pitfall:** without this check, a first attempt had `sd_handle_select` in flash. The
update hung and the KFF2 had to be written again over DFU: jumper BOOT0–3.3 V on J1, then
`dfu-util -a 0 -s 0x08000000:leave -D <file>.upd` (STM32CubeProgrammer fails over DFU on
the H7B0 when it reads the option bytes).

### 6 – crt_swap bank table at start-up

`crt_swap_ptr[256]` was preset with a fixed table (256 lines `CRT_BANK(0..63)`), exactly
what `crt_swap_init()` sets. The table is gone; `crt_swap_init()` runs once at start-up.
Only the Magic Desk 16K bus handler reads the table, and `crt_load_file()` always runs
`crt_swap_init()` before it starts; `load_crt()` does not start Magic Desk 16K from RAM
after a reset. Flash image −1 008 B.

### 7 – D64 swap list in the AHB SRAM

`swap_list` (16 × 128 characters = 2 KB) moves from the DTCM to the AHB SRAM
(`.sram2.5`). It is used only when mounting a D64 (`autoswap.lst`), on a disk swap with
the SPECIAL key and by "Add to autoswap.lst" – never by a bus handler. The area is not
cleared at start-up; only entries below `swap_count` are read, which
`d64_load_swap_list()` sets first. DTCM −2 048 B; AHB SRAM 121 344 of 131 072 B used.

### 8 – REU commands

With the drive emulation active, the REU is controlled over the command channel: `R-I`
(info line), `R-L:name` (load and connect a REU, G64, D64 or D81 image), `R-S[:name]` (save
back to the connected image or to a new file, `@` overwrites, a path is allowed and the
folder is created). See `README.md`, REU commands, for the status codes. Unknown `R-`
commands answer `31,SYNTAX ERROR` like a 1541, and so does a command whose utility
(`g64conv.r.arm`) is missing.

A G64 loads like a REU image; only its logical length (from the G64 header) is saved. A
D64 (35/40 tracks, with or without error table) is converted to a G64 when loaded; on
saving, a G64 that converts without loss is written as `.d64`, otherwise as `.g64`. The
conversion is the resident utility `g64conv.r.arm`; the firmware only calls it
(`g64conv.c`, each entry point checked on its own). A D81 (819 200 bytes, or 822 400 with
error table) is loaded as it is to the start of the REU and saved as its first 819 200 bytes
(for RFDC1581, which writes a D81 from the REU to a 1581). When the launcher asks to save a changed REU (after a reset), a D81 at the start of the
REU (header block on track 40 sector 0 with the marks `D` and `3D`) is offered as `.d81`, like a
G64 as `.d64`; the error table that follows the image (RFDC1581 writes it, `R-L` of a D81 without
one fills it with 1 = no error) is saved with it only if it holds an error.

Also fixed: `reu_load_file()` read the 1 MB REU with a u16 length. Small `strrchr` and
`strncpy` in `runtime.c` (the C library versions pull in a 206 byte `strchr`).
ITCM +576 B.

### 9 – Device numbers

The drive emulation answers on two numbers (settings menu F5):

- **Permanent drive ID** 12–30 (default 12), stored in reserved bytes of `.KFF2.cfg`. The
  drive always answers on it.
- **Secondary drive ID** 8–11: `auto` (default) takes the first of 8–11 on which no other
  device answers, the menu shows it, e.g. "auto (9)"; `8`–`11` fixes the number
  (`cfg_file.device_fixed`, a former reserved byte, 0 = auto). A fixed number is only useful
  if no other device is switched on with it - else Kernal accesses go to the KFF2 and
  direct bus accesses (fast loaders) to the other device.

The launcher finds the free number with a bus test (LISTEN/SECOND/UNLISTEN on the command
channel) when it leaves the menu for the drive emulation and when the settings are opened.
An autostart of a PRG, D64 or D81 does not run the launcher, so the C64 part (`disk.s`)
tests the bus itself after the reset, after waiting about 2.6 s for the drives to start up
(a drive addressed during its start-up misses ATN and blocks the bus). Programs are loaded
from the secondary ID if there is one, so software that expects device 8 runs without a
drive on 8. CRT and Kernal starts are not affected.

**Change for users:** the old setting 8–11 in the config flags
(`CFG_FLAG_DEVICE_NUM_D64_*`) is no longer used.

**Protocol note:** the launcher handles `CMD_BUS_TEST` outside its menu loop; for the
settings it runs the bus test itself and sends the result with `REPLY_SETTINGS`.
ITCM +144 B (first version).

### 10 – Utility menu entries from C64 programs

A C64 program in `/utilities` can carry a table after its BASIC line (`$080D`: `JMP start`,
`"KFFU"`, version, count, then per entry type, action, 6 bytes of extensions and a
0-terminated text). Type `U` with action `R` appears in the utility menu (F3) and starts
the program like RETURN in the SD menu. Unknown types and actions are skipped. The firmware
reads the first 128 bytes of each program when it builds the menu and keeps nothing in
RAM. ITCM −48 B (the directory functions move to flash as well).

### 11 – RFDC support

RFDC (REU Fast Disk Copy, `rfdc/`) keeps what it reads as a "capture" in the REU (layout
in `rfdc_layout.h`). New commands: `R-G` (capture → G64 at the start of the REU), `R-A`
(G64 → capture), `R-N` (disk name of the G64 as a file name, answer `00,<NAME>`), `R-M`
(back to the menu, in the folder of the image written from the file options; the REU is
not marked as changed). A G64 is made write-ready when loaded into the REU (every block
after a sync starts on a byte boundary, as the 1541 reads it). KFFU type `F` with action
`W` gives an entry in the file options of D64/G64 that loads the image into the REU,
converts it into the capture and starts the program with a job block. The work is done by
`g64conv.r.arm`. ITCM +304 B, mostly the commands in `disk_handle_command`, which stays in
the ITCM like the whole drive emulation.

The same entry for a D81 (RFDC1581) loads the D81 as it is (no conversion) and leaves the
job block and the return block after the D81 and its error table (`RFDC81_JOB` /
`RFDC81_RET` at `$0C9000`), because `RFDC_JOB` / `RFDC_RET` lie inside a D81. `R-M` takes
the return block from `RFDC81_RET` if the REU holds a D81; a D64/G64 job clears an old D81
job.

### 12 – RFDC sources

C64 and drive parts of RFDC, built with `rfdc/build.sh`; `rfdc/README.md` (design and
pitfalls), `rfdc/MANUAL.md` (usage).

### 13 – Test programs

`test/` with test programs and data, `test/README.md` lists the steps and the expected
results.

### 14 – SD card access from the PC over USB

While the launcher runs, the firmware itself answers new commands of the EF3 USB handshake
(`usb_files.c`); any other start (EF3 menu commands) goes on to the launcher unchanged:

- `EFSTART:PUT` - a file to the SD card; missing folders of the target path are created
  (answer `0x80` instead of 0).
- `EFSTART:GET` - a file from the SD card.
- `EFSTART:DIR` - list a folder, optionally with subfolders.
- `MNU` - answer, then restart the launcher once the USB fifo is empty (so it shows new
  files); `ef3usb` sends it after the last file of a `p`.
- `TST` - counter words as fast as possible, to check the USB path.

Paths are relative to the launcher folder or absolute. Blocks of 4096 bytes with an answer
each, a sum at the end. Every answer starts with a marker (`A5 'KFFSD'`), so the PC side
resyncs after a broken-off command; a new command from the PC ends a running output at
once, and the firmware stops sending after 2 s when the PC no longer reads
(`usb_flush()` in `usb.c`).

PC side: `3rd_party/ef3utils` (EF3 USB Utilities by Tom-Cat, Kung Fu Flash version by Kim
Jorgensen, extended): `ef3usb <port> p file|pattern ... [sddir]`, `g path [file]`,
`d sd|sdr [dir]`, `u [KB] [chunk]`; the port can also be `host:port` (TCP, e.g. VICE). The
launcher ignores these commands (`ignored_cmds` in `launcher/main.c`).

## Not changed

- All bus handlers and their timing, the drive emulation (apart from the new commands),
  FatFs, SD driver, the USB driver (apart from `usb_flush()`, part 14).
- The reloading logic of `crt_swap.c` and the swap list.
- The format of `.KFF2.cfg` (only reserved bytes are used).

## Origin of affected parts

- `cartridges/crt_swap.c` (bank reloading over 1 MB): Lroby74, taken over by Holger.
  Commit 6.
- D64 swap list: originally natas666 (Codeberg natas666/KungFuFlash2,
  `mf-reu-destest-kernal`), extended by Holger (`5b1bbc7`). Commit 7.
- `fatsort.c`: KFF 1.55, unchanged in dirsort.arm.

## Test status

Tested on hardware: firmware update (also back to the old version), menu, sorting, swap
list, Magic Desk 16K 2 MB bank test, REU commands, device numbers with and without a
1541, utility menu with KFFU tables, all utility item types and services, RFDC copy (read
31.6 s, write 54.4 s) and writing an image from the file options (53.9 s, 40 tracks), a
missing utility (31). Also in VICE with the high-level emulation (branch `enhanced-utilities-hle`).

Later parts: SD card over USB (part 14) tested on hardware with `ef3usb` under Windows.
The secondary drive ID setting (part 9, auto/fixed and the bus test at autostart) and
writing a D81 from the file options (part 11) are not tested on hardware yet.

Not tested: cancelling the sort, a real Magic Desk 16K game over a longer time, GMod2,
Magic Desk Plus, EasyFlash (EAPI), Kernal emulation, Magic Formel, NTSC, diagnostic mode.

## Build notes

- The version must have exactly four characters after the "v" (e.g. `2.07`); otherwise the
  footer of the launcher cuts off the "p" of "Help".
- Build and replace the utilities together with a firmware that changes the API
  (`make -C firmware/utilities`).
- Python 3 is needed for `check_flash_code.py` and `mkutil.py`.
- `./package.sh` builds firmware, utilities and RFDC and packs one zip for the SD card:
  `kungfuflash_v<version>.upd` (lower case) and the folder `utilities/` (utilities, RFDC1541, RFDC1581) (output in `/tmp/kff2-package`).
- `main.c`, `README.md` and the linker script have CRLF line ends – keep them.

## Reserves (not done)

- 3 KB DTCM (`crt_swap_ptr`, `crt_swap_used`, `crt_swap_offset`) are only needed while a
  Magic Desk 16K CRT runs; `crt_swap_init()` sets them up completely before each use. They
  could share memory with data that never lives at the same time (`d64_state` 1.6 KB,
  `t64_state` 0.7 KB). Not done: no need now, and the coupling would be hard to see.
- `crt_swap_offset` (1 KB) is used only by the reloading routine, not by the bus handler,
  and could leave the DTCM.

## Side findings (not part of this series)

- `d64_save_swap_list()` does not check that opening `autoswap.lst` worked and writes
  anyway (write-protected or full card).
- `crt_swap_setup()`: bank 0 starts with the lowest eviction priority ("the loader in bank
  0 is the last to be thrown out"), but after a pass without selecting bank 0 again it is
  the oldest and is evicted first. Costs at most one reload.
- Some Magic Desk 16K CRTs carry type 79 (Hyper-BASIC) in the header, e.g. an
  "svc_md2.crt" named "Magic Desk 16K". KFF2 and VICE use 85; with the type corrected the
  CRT runs.
- `memory.h`: the comment "Remaining 32kB AXI SRAM" means the AHB SRAM (`.sram2`).
