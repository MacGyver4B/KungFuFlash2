# Proposal: Magic Desk 16 up to 2 MiB and manual MPE launch

Mean Hamster proposes two independent contributions to r107sl/KungFuFlash2, targeting main at 60b82792bd8275f4ca9e9c43300766e02b05dfcf. This document is for design discussion; it does not contain an implementation patch or claim that a new combined firmware has passed hardware testing.

Both additions would use the existing KFF2 file browser. No automatic MPE launch or automatic HamsterOS startup is proposed.

## 1. Magic Desk 16 / CRT type 85

Add canonical 32 KiB through 2 MiB Magic Desk 16 CRTs. The larger limit applies specifically to CRT hardware type 85.

- Support 2, 4, 8, 16, 32, 64 or 128 contiguous 16 KiB banks mapped at $8000-$BFFF.
- Implement the mirrored $DE00-$DEFF bank register: bits 0-6 select the bank and bit 7 disables the cartridge, with bank masking for smaller images.
- Use the existing 1 MiB cartridge buffer as 64 resident bank slots. Images above 1 MiB keep their CRT file open for cache refills.
- On a cache miss, hold the C64 with /DMA, read the requested bank in foreground code, and resume on a fresh bus-timing boundary. Keep SD access out of the bus interrupt and never evict the active bank.
- Reject invalid CHIP layouts and recover safely to the launcher after read failures.

The earlier public contribution and timing refinement are available in [upstream issue 55](https://codeberg.org/KimJorgensen/KungFuFlash2/issues/55) and [commit fac4317](https://codeberg.org/MeanHamster/KungFuFlash2/commit/fac431736e2a96fcf245a517852a02f30648f149). We propose porting the maintained implementation, including that refinement.

This mode occupies cartridge/REU RAM while active. It does not provide simultaneous full-size REU emulation or direct VIC-II cartridge fetches. An uncached bank pauses the CPU, so timing-sensitive software needs testing on the resulting build.

## 2. Manual KFF2 MPE launch and native host

Recognize .MPE in the file browser and run a compatible package when the user selects it. The package contains a C64 receiver, native STM32 module and content. The firmware host supplies storage, input, SID access, display transfer and error reporting.

For packages using Prism+, the compiled renderer travels with the package's native module and runs from RAM. The renderer and game engines do not need to be built into the 128 KiB firmware image. The proposed firmware contribution covers the loader and required device-service/transfer interface; Prism+ renderer implementation source remains outside this contribution.

The KFF2 format is KFP1 versions 1/2, with KFM1 module ABI 8. Teensy MGC1/MVM files share the .MPE extension but are different platform formats and must be rejected. Existing checks cover platform, package identity, memory profile, sizes, entry point, bounds and CRCs, including independently compressed LZ4 content blocks. Modules are trusted native code; checksums detect damaged files and do not sandbox executable modules.

We suggest splitting this contribution into a manual game host and a separately reviewable desktop-service extension for manually selecting HAMSTEROS.MPE. The desktop extension must preserve its ABI 1 callbacks, including file operations, launch/return and device services. A game-host-only build must reject desktop packages until those callbacks exist. The initial host should retain explicit supported package identities rather than imply that arbitrary ARM binaries or every engine are supported.

### Manual launch requirements

- Do not probe for /HAMSTEROS.MPE at power-on or give it startup priority.
- Do not make a selected .MPE a persisted automatic startup target. Removing only the root-file probe is insufficient because ordinary file selection saves configuration.
- Preserve existing CRT/PRG startup settings and explicit file-browser actions.
- Retain one-shot reset handoffs only to complete an explicit user action, consume the intent before launch, and return subsequent reset/menu recovery to the original launcher without retaining a desktop re-entry target.
- Preserve the normal PRG-loader trampoline until the C64 receiver completes the KFM1 handshake.

### Reviewable deliverables

The firmware contribution need not bundle game engines or commercial content. We propose supplying a reproducible host build, format/ABI documentation, reusable package tooling, synthetic tests and an original-data-free demonstration. Retain KFF2's license and all contributed component notices; engine distributions remain separate with their own terms and obligations.

## Integration and validation

Type-85 caching, MPE modules and ordinary REU emulation reuse the same RAM, so the modes need explicit ownership transitions. Integration of the separate mf-reu-destest-kernal development branch can be considered later; its REU file handling and saved-settings changes would need reconciliation and unsaved-image protection.

For each contribution:

- Build the launcher and firmware, checking flash/RAM/stack budgets and updater layout.
- Run host tests and PAL/NTSC C64-client checks, including malformed packages/CRTs, short reads, SD errors, repeated selection, reset and launcher return.
- Check existing cartridge, REU, disk and USB behavior for regressions.
- For MPE, test cold boot with valid and invalid .MPE files present, previously saved MPE startup settings and stale desktop-return records. None should cause automatic MPE launch.
- Test the desktop's explicit launch, Quit/recovery and device-service callbacks separately.

Physical PAL/NTSC testing must qualify the exact resulting firmware. The earlier Type-85 proposal records historical hardware testing; it does not qualify a new combined build.

We would welcome feedback on this split and the host interface before preparing the implementation PRs.
