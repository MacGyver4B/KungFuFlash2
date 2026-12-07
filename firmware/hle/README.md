# Kung Fu Flash 2 high-level emulation (HLE) for VICE

This folder builds the KFF2 firmware as a library for VICE (`libkff2hle.a`).
The STM32 is not emulated: the firmware logic (launcher menu, loader, disk
drive emulation, REU commands, FatFs) runs on the host, the hardware layer is
replaced. The interface to VICE is `kff2hle-api.h` (owned by the VICE side,
branch `kff2` of the VICE fork; copy kept here).

| File | Replaces / purpose |
|---|---|
| `firmware_hle.c` | `main.c`: the firmware as one translation unit, HLE main loop |
| `hle_hal.c` | `stm32h7b0xx/hal.c`, `c64_interface.c`, `diskio.c`, USB, USART, flash |
| `hle_cartridge.c` | `cartridges/cartridge.c`: KFF registers, REU of VICE, CRT start via VICE |
| `kff2hle_lib.c` | `kff2hle_*` API, firmware restart (reset of `.data`/`.bss`) |
| `test/hosttest.c` | Smoke test with a dummy host |

Build (needs gcc/binutils on ELF and cc65 for the launcher):

    make            # build/libkff2hle.a, launcher embedded
    make test       # smoke test with an empty FAT32 SD image (mkfs.fat)

With a VICE build of the `kff2` branch (headless is enough):

    VICEBUILD=~/build-kff2 test/vice-link.sh          # x64sc-kff2 with this library
    VICEBUILD=~/build-kff2 VICESRC=~/vice/vice test/vice-reu.sh   # REU command test

`KFF2HLE_TRACE=1` in the environment logs every wait of the firmware.
The SD card image should be at least 64 MB for FAT32 (FatFs refuses FAT32
with too few clusters).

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
  This needs ELF; a Windows build needs another way.
- **Timer checks** do not wait (like on the hardware); only a loop polling
  the timer alone lets the C64 run until the deadline. Otherwise a reply of
  the C64 would be seen only after the timer ran out.
- **Status LED**: only shown together with a change of the memory
  configuration. The C64 switches the configuration itself (`$DE02`, handled
  by VICE), so the firmware must not resend its own idea of it for an LED
  change. The API has no LED-only call yet.
- **Menu button / C64 reset** are handled like the interrupts of the real
  hardware when `host->wait()` reports them. A reset done by the firmware
  itself (`host->c64_reset()`) does not restart the firmware.
- **REU**: the REU of VICE (`host->reu_mem()`), kept enabled while the REU is
  enabled in the settings and no cartridge runs (disabling would lose its
  content, which `crt_buf` keeps on the real hardware). Dirty flag via
  `host->reu_dirty()`.
- **Cartridges**: the CRT file is handed to VICE (`host->cartridge_attach()`);
  plain ROM files (up to 16k) are wrapped into a generic CRT. VICE emulates
  the cartridge; the menu button brings back the launcher.
- **Not emulated**: EasyFlash 3/USB mode (PRG "Load", USB), firmware update,
  diagnostics, cartridge RAM/EEPROM files of the KFF2.

Changes in the common firmware code are limited to `#ifdef KFF2HLE` (CRT start
in `loader.c`) and the REU access helpers (`reu_mem()` etc.).
