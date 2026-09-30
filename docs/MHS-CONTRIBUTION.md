# KFF2 cartridge and manual MPE support

This contribution supplies the implementation for three additions:

1. Magic Desk 16 / CRT type 85, from 32 KiB through 2 MiB.
2. Manual KFP1 `.MPE` package selection in the original KFF2 browser.
3. Experimental read-only EasyFlash / CRT type 32 at 2 MiB and 4 MiB.

MPE is [Mean Hamster Power Engine](https://meanhamster.com/games/mpe-power-engine):
packaged native game engines and applications for C64 cartridges. A KFF2 package
contains its C64 receiver, compiled STM32 module and content. Firmware provides
storage, input, SID and display-transfer services. The compiled renderer runs
from the package in AXI RAM. Renderer and game-engine source are distributed
separately from this host contribution.

The Type-85 and MPE implementations come from Mean Hamster's existing firmware
that has been used and tested on real KFF2 hardware. This source contribution
retains their bus/DMA/storage implementation and checks the combined build.
Its manual startup policy is described below. The newer large EasyFlash
extension has production-loader and VICE checks; physical testing of that
extension remains pending.

## Cartridge behavior

Type 85 uses 2–128 contiguous 16 KiB banks at `$8000–$BFFF`. The mirrored IO1
register selects bits 0–6 and disables the cartridge through bit 7. The existing
1 MiB buffer holds 64 banks; misses hold the CPU with `/DMA`, refill from SD in
foreground code and resume on a fresh bus boundary. No SD access occurs in the
bus ISR, and the active bank cannot be evicted.

Large EasyFlash reuses that cache, with 128/256 logical banks, ordinary `$DE02`
controls and IO2 RAM. It is a ROM extension; regular 1 MiB EasyFlash retains its
existing EAPI behavior. See [the format notes](EASYFLASH-ROM.md) and the
[public format and VICE patch](https://github.com/ziggystar12/MHS-GAME-SUPPORT/pull/1).
Sparse images retain their capacity through a CHIP in the final bank.

The cartridge cache and MPE modules own the same AXI arena as the REU in their
respective modes. A cache miss pauses the CPU, which can affect raster/audio
timing. Direct VIC-II access to the Type-85 cache is not provided.

## MPE host

The exported headers document KFP1 v1/v2, KFM1 ABI 8 and desktop ABI 1. KFP1 is
the KFF2 format; existing Teensy MGC1/MVM packages use a different format.
Modules are trusted native code. Header, bounds, memory-profile, executable CRC
and content-block checks reject malformed files but do not sandbox modules.

The host includes game file services, SID/input/display transport and manual
HamsterOS file/IEC/settings/launch services. The immutable display-address table
is included as a firmware asset. The renderer's image fitting, motion analysis,
scheduling and code generation are outside this source contribution. Commercial
game assets are supplied by each owner separately.

MPE startup is manual:

- A root `HAMSTEROS.MPE` is never probed at boot.
- Selecting an MPE does not overwrite the previous saved CRT/PRG startup target.
- Legacy saved MPE startup targets are ignored.
- Desktop launch/BASIC actions use one-shot reset handoffs, consumed before
  execution. Reset/menu recovery returns to the original launcher without an
  automatic desktop return.
- The original PRG trampoline remains installed until the receiver's KFM1
  handshake completes.

## Build and checks

Install Node.js, GNU Arm 11.3.1 (Cortex-M7 hard-float), cc65 and a host GCC.
Set `ARM_PREFIX` to the compiler prefix and `CC65_HOME` to the SDK directory
containing `bin/` and `lib/c64.lib`. On Windows the scripts use `.exe` tools;
elsewhere they use the unsuffixed tools. `CC` can select the host GCC.

From the repository root:

```text
npm test
npm run build
```

The build compiles the original C64 launcher and firmware, enforces the 96 KiB
firmware and 16 KiB launcher limits, and creates a 128 KiB updater under
`.build/firmware/SD/`. The contribution build defaults to version `2.C01`;
`KFF_VERSION` overrides it. It never flashes hardware or copies files to a card.

Tests execute production cartridge, MPE bus, storage, IEC, package-reader and
startup functions with synthetic data/peripherals. They cover upper banks,
repeated cache misses, controls and IO2, malformed files, failed SD recovery,
CRC/bounds checks, old startup settings and one-shot desktop handoffs. These
tests require no commercial originals or renderer source. Test and build
reports remain under `.build/`.

The contribution targets `r107sl/main` at
`60b82792bd8275f4ca9e9c43300766e02b05dfcf`. The separate
`mf-reu-destest-kernal` branch is not required by these additions.

## Licenses

Upstream KFF2 and bundled component notices remain intact. The host headers,
MPE adapters and transfer table retain their MIT notices; see
[LICENSE-host.txt](../mpe/LICENSE-host.txt). Altered upstream files are identified
by this contribution and its commit. No rights to commercial game data are
granted by the host license.
