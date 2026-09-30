# KFF2 cartridge and manual MPE support

This contribution supplies the implementation for four additions:

1. Magic Desk 16 / CRT type 85, from 32 KiB through 2 MiB.
2. Manual portable MGC1 and legacy KFP1 `.MPE` selection in the KFF2 browser.
3. Experimental read-only EasyFlash / CRT type 32 at 2 MiB and 4 MiB.
4. Alphabetical SD browsing with directories first and light-blue folder text.

MPE is [Mean Hamster Power Engine](https://meanhamster.com/games/mpe-power-engine):
packaged native game engines and applications for C64 cartridges. A portable file
contains each device's compiled module and receiver plus game content. KFF2 picks
its STM32 module and C64 receiver from the same file. Firmware provides
storage, input, SID and display-transfer services. The compiled renderer runs
from the package in AXI RAM. Renderer and game-engine source are distributed
separately from this host contribution.

The package reader and extended EasyFlash loader use the qualified source from
Mean Hamster firmware 2.H17. John reported that 2.H17 works on his KFF2 on
September 29, 2026. Its updater SHA-256 is
`11c298eb32e8b689db26c09de0818f85db93229837d29583787a4ce6457167b0`.
That report does not identify a 2/4 MiB CRT scenario or a full game playthrough.
This contribution has a separate manual startup policy and updater, version
2.C03. Its combined build and software checks pass; that exact updater and
extended-CRT timing on physical hardware still need testing.

## SD browser

Sorting is read-only and uses full filenames for searches, paging and selection.
The 128-entry batch cache begins 4 KiB into the shared buffer, preserving the
launcher path/listing traffic that caused the blank listing in H23. Cursor state
uses spare AHB SRAM so the native-module stack allowance stays unchanged.
Folders remain blue when highlighted. The title and F1 Help move two columns
left and have compile-time width guards.

John confirmed the corresponding 2.H24 browser fixes work on his KFF2 on
September 30, 2026. The production browser regression checks 517 visible entries,
forward/back pages, searches, every selection, long names, shared transport,
folder colors and SD failures. The compiled C03 launcher also passed screen
and color-memory checks against the stock C64 KERNAL. H24 has optional desktop
startup; C03 retains the manual policy below and has its own hardware test boundary.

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
Sparse images retain their capacity through a CHIP declaring the intended
bank range. Missing banks/halves read as `$FF`; ROMH at `$E000` is accepted.

The cartridge cache and MPE modules own the same AXI arena as the REU in their
respective modes. A cache miss pauses the CPU, which can affect raster/audio
timing. Direct VIC-II access to the Type-85 cache is not provided.

## MPE host

The exported headers document KFM1 ABI 8 and desktop ABI 1. The reader accepts
existing KFP1 v1/v2 and portable MGC1 files with a KFF2 target directory. A
portable file keeps the existing Teensy MGC1/MVM format; it adds KFF2's own
compiled payload without changing either device's engine ABI. Identical content
is shared; different converted content remains an explicit target asset.
See [PORTABLE-MPE.md](PORTABLE-MPE.md) for the target layout and admission checks.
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
`.build/firmware/SD/`. The contribution build defaults to version `2.C03`;
`KFF_VERSION` overrides it. It never flashes hardware or copies files to a card.

Nine test suites execute production cartridge, MPE bus, storage, IEC, package-reader and
startup functions with synthetic data/peripherals. They cover upper banks,
repeated cache misses, controls and IO2, sparse banks, malformed files, failed SD
recovery, CPU/ABI/title/CRC/bounds checks, old startup settings and one-shot desktop handoffs. These
tests require no commercial originals or renderer source. Test and build
reports remain under `.build/`.

The current contribution builds to 86,028 firmware bytes, inside the original
96 KiB limit, with the original 16 KiB launcher and 128 KiB updater. The portable
test has 15 synthetic cases; the extended-CRT test uses complete 1/2/4 MiB and
sparse 2/4 MiB fixtures. All five currently offered KFF2 packages (Doom, Larry 2,
Space Quest III, Loom and Monkey Island) also passed the contribution's production
reader through their full content. Those private package checks do not establish
gameplay acceptance and their commercial data is not included.

The 2.C03 updater SHA-256 is
`6e1daada594e7de72ce386af20ec6361bb5da5b65e07b45520d8c0813f9615fb`.

The contribution includes `r107sl/main` at
`9c84d999f4e2f5b2c7688cbc37a127069f5401b0`. The separate
`mf-reu-destest-kernal` branch is not required by these additions.

## Licenses

Upstream KFF2 and bundled component notices remain intact. The host headers,
MPE adapters and transfer table retain their MIT notices; see
[LICENSE-host.txt](../mpe/LICENSE-host.txt). Altered upstream files are identified
by this contribution and its commit. No rights to commercial game data are
granted by the host license.
