# Kung Fu Flash 2 high-level emulation (HLE) for VICE

This folder builds the KFF2 firmware as a library for VICE (`libkff2hle.a`).
The STM32 is not emulated: the firmware logic (launcher menu, loader, disk
drive emulation, REU commands, FatFs) runs on the host, the hardware layer is
replaced. The interface to VICE is `kff2hle-api.h` (owned by the VICE side,
branch `kff2` of the VICE fork; copy kept here, version 2).

| File | Replaces / purpose |
|---|---|
| `firmware_hle.c` | `main.c`: the firmware as one translation unit, HLE main loop |
| `hle_hal.c` | `stm32h7b0xx/hal.c`, `c64_interface.c`, `diskio.c`, `rtc.c`, USB, USART, flash |
| `hle_cartridge.c` | `cartridges/cartridge.c`: KFF registers, REU of VICE, CRT start via VICE |
| `hle_utilities.c` | Loader of `utilities.c`: the utilities built for the host |
| `kff2hle_lib.c` | `kff2hle_*` API, firmware restart (reset of `.data`/`.bss`) |
| `vice-link.sh` | Links an `x64sc` of a VICE build with this library |

Build (needs gcc/binutils and cc65 for the launcher):

    make            # build/libkff2hle.a, launcher embedded
    make test       # smoke test with a dummy host (test/hle/hosttest.c)

VICE needs the KFF2 cartridge of the VICE fork (MacGyver4B/vice-lre-simlink,
branch `kff2`, contained in `all-in-one`); a headless build is enough:

    VICEBUILD=~/build-aio ./vice-link.sh /tmp/x64sc-kff2

The VICE tests are in `test/hle` (see `test/README.md`).

`KFF2HLE_TRACE=1` in the environment logs every wait of the firmware.
The SD card image should be at least 64 MB for FAT32 (FatFs refuses FAT32
with too few clusters).

## Interface C64 <-> microcontroller (emulated by the VICE cartridge)

In launcher and drive emulation mode (`cartridges/kff.c`, `launcher/disk.s`):

| Address | Read | Write |
|---|---|---|
| `$DE00` | data from the KFF buffer, read pointer +1 | data to the KFF buffer, write pointer +1 |
| `$DE01` | command/reply register | command/reply register |
| `$DE02` | KFF RAM | control: bit 0 = 1 KFF ROM on (16K), 0 off |
| `$DE04/05` | read pointer (in the KFF RAM) | – |
| `$DE06/07` | write pointer (in the KFF RAM) | – |
| `$DE09` | ID register (like the EF3 USB control) | – |
| `$DE03`, `$DE08-$DEFF` | KFF RAM (wedge code, test byte for the sync) | KFF RAM |
| `$8000-$BFFF` | launcher ROM (16K) when on; Ultimax at start | – |

The microcontroller puts a command into `$DE01`, the C64 answers with a reply code in the
same register; data goes through `$DE00` and a buffer (`dat_buf`). Long actions (SD card)
use `CMD_WAIT_SYNC`: the C64 saves 22 bytes from `$0100`, waits there in a loop (IRQ off)
for `CMD_SYNC` and then checks the KFF RAM through `$DE03`.

## Pitfalls

- **Device number:** no VICE drive and no virtual device (traps) may be active on a
  number of the KFF2 drive emulation.
- **Wedge only in disk mode:** it is active when a PRG is started with RETURN or a folder
  or image is mounted, not with "Load" and not for BASIC via F7 (REU on, wedge off). The
  HLE does the same.
- **Reproducible runs:** the firmware runs only at fixed points of the emulation and its
  time counts as emulated cycles; nothing may depend on the speed of the PC, the file
  system cache or the time of day (see the clock below).
- **Static data:** the firmware is one translation unit (`main.c` includes the `.c` files)
  and relies on a restart being a hardware reset; the HLE resets `.data`/`.bss` on every
  restart (see Restart below).
- **Not transferable:** cycle-exact assembler handlers (Kernal emulation, Magic Formel)
  and DMA handlers - not needed, VICE emulates the cartridges itself.

## How it works

- **Waiting**: the firmware only gives control back to VICE in
  `host->wait()`: when it waits for a reply of the C64 (`kff_get_reply`),
  for a timer or delay (emulated cycles via `host->clk()`) or polls a button.
- **Restart** (`restart_to_menu()`, `system_restart()`, MCU reset on the real
  hardware): `kff2hle_lib.c` jumps back to the start (`longjmp`) and restores the
  initial `.data` and clears `.bss` of the firmware. The Makefile renames
  these sections of `firmware_hle.o` to `kff2hle_data`/`kff2hle_bss`. The
  persistent buffers (`.uninit`/`.sram`: KFF RAM, data buffer, menu
  signature, ...) become `kff2hle_keep` (NOBITS) and survive the restart.
  GNU ld provides the section limits (`__start_`/`__stop_`) for ELF (Linux)
  and for PE (mingw, Windows build of VICE); for mingw checked in the
  symbol table, not run on Windows here.
- **Timer** like the SysTick: periodic, `timer_elapsed()` is true once per
  period and checks without waiting; only a loop polling the timer alone lets
  the C64 run until the deadline. Otherwise a reply of the C64 would be seen
  only after the timer ran out.
- **Status LED**: LED changes use `crt_control(KFF2HLE_CRT_KEEP | LED)`
  (API 2). The C64 switches the memory configuration itself (`$DE02`,
  handled by VICE), so an LED change must not resend the configuration known
  to the firmware.
- **Menu button / C64 reset** are handled like the interrupts of the real
  hardware when `host->wait()` reports them. A reset done by the firmware
  itself (`host->c64_reset()`) does not restart the firmware.
- **REU**: the REU of VICE (`host->reu_mem()`), kept enabled while the REU is
  enabled in the settings and no cartridge runs (disabling would lose its
  content, which `crt_buf` keeps on the real hardware). Dirty flag via
  `host->reu_dirty()`. Without a 1 MB REU in VICE (REU off in the settings,
  cartridge running) the REU commands work on `crt_buf`, as on the KFF2.
- **Cartridges**: the CRT file is handed to VICE (`host->cartridge_attach()`);
  plain ROM files (up to 16k) are wrapped into a generic CRT. VICE emulates
  the cartridge; the menu button brings back the launcher.
- **Utilities**: the ARM images cannot run on the host. g64conv, dirsort and
  apitest (`test/apitest`) are built for the host and linked in. A file in
  `/utilities` still decides whether a utility is there, like on the KFF2:
  `g64conv.r.arm` (any content, also empty) makes the host build of
  `g64conv` available. Menu items and entries come from the host build.
- **Clock**: runs on the emulated cycles (reproducible), not set after
  power-on, kept over a firmware restart, like the KFF2 without battery.
- **Not emulated**: EasyFlash 3/USB mode (PRG "Load", USB), firmware update,
  diagnostics, cartridge RAM/EEPROM files of the KFF2.

Changes in the common firmware code are limited to `#ifdef KFF2HLE`: CRT start
and the REU access helpers in `loader.c`, the loader in `utilities.c`, and
`runtime.c` (memcpy etc. for the ARM images) in the utilities.
