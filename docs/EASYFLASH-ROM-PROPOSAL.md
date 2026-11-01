# Proposal: standalone 2 MiB and 4 MiB EasyFlash ROM support

I would like to propose extended EasyFlash ROM loading as a separate feature,
independent of the broader MPE contribution in
[PR #1](https://codeberg.org/r107sl/KungFuFlash2/pulls/1). This document proposes
the format and integration boundary; it does not add a firmware implementation.

The use case is larger C64 cartridge games, including AGI-64 adventures, that
need more than the ordinary 1 MiB EasyFlash capacity while retaining its paired
ROML/ROMH windows. This extends the original EasyFlash design; original
EasyFlash hardware and stock emulators do not gain these capacities automatically.

Our custom KFF2 firmware already supports 2 MiB and 4 MiB EasyFlash on physical
hardware and is in use by hundreds of users. This is established functionality
in our distribution. The proposal is to bring it into your shared-cache
architecture, preserving the existing physical acceptance of our implementation.

## Cartridge format

| ROM capacity | 16 KiB bank pairs | Bank mask at `$DE00` |
| --- | --- | --- |
| 1 MiB, existing behavior | 64 | `$3F` |
| 2 MiB extension | 128 | `$7F` |
| 4 MiB extension | 256 | `$FF` |

Use CRT hardware type 32 and the existing 16-bit CHIP bank field. Each bank
contains an 8 KiB ROML packet at `$8000` and an 8 KiB ROMH packet at `$A000`;
accept `$E000` as an alternative ROMH packet address. Accept ROM and FLASH
packet types as initial read-only bytes.

Preserve `$DE02` mode and LED controls, the 256-byte RAM at `$DF00-$DFFF`, and
reset to bank 0 with the ordinary EasyFlash boot mapping. The additional bank
bits belong to `$DE00`; bit 7 there is a bank bit for 4 MiB, not the Magic Desk
cartridge-disable bit.

Infer capacity from the highest CHIP bank: 0-63 selects 1 MiB, 64-127 selects
2 MiB, and 128-255 selects 4 MiB. A sparse extended image must retain at least
one packet in the intended capacity range. Missing banks and halves read as
`$FF`. Reject duplicate halves, bank numbers above 255, unsupported addresses
or packet types, incorrect sizes, truncated packets, and overflowing lengths.

## Integration with the proposed shared CRT cache

The relevant feedback is in
[the Magic Desk discussion](https://codeberg.org/KimJorgensen/KungFuFlash2/issues/54#issuecomment-26973548):
the concern is the complexity of the KFF2 DMA-handler integration, frequent SD
writes, and compression in a general-purpose swap service. I would prefer to
keep the EasyFlash format independent of those cache-policy choices.

The proposed integration is a ROM loader and EasyFlash adapter for the shared
CRT cache you are developing. It should not require merging the MPE host,
desktop startup, browser changes, or a second cartridge-cache implementation.
The initial scope does not require persistent bank profiles, SD writes, or
compressed resident banks. LRU versus LRU-2 can remain a shared-cache decision.

Keep the existing 1 MiB cartridge RAM buffer. An extended image needs an index
of up to 256 logical bank pairs, backed by the open CRT file. A resident-bank
selection should remain a fast mapping operation. A cache miss must hold the
C64 while the foreground code reads both halves, publish only a complete bank,
preserve the selected EasyFlash mode, and resume with the bus handler ready.
Filesystem calls stay outside the cartridge bus interrupt. SD failure must
release the hold and recover safely to the launcher.

This still needs the physical `/DMA` hold signal: a simple bank-register
extension alone cannot fit 2 or 4 MiB into a 1 MiB buffer. Reusing the shared
cache's agreed hold/resume mechanism avoids prescribing a separate KFF2 DMA
handler for this feature. Cache-miss pauses can still disturb raster or audio
timing; this proposal does not promise transparent, cycle-exact ROM access.

Counts and invalid-bank markers must represent 256 banks without wrapping a
byte-sized count or confusing bank 255 with an empty slot. Preserve ordinary
1 MiB EasyFlash's existing loader, EAPI, USB behavior, and save path.

## Writes and saves

The enlarged images are ROM-only. Do not extend EAPI flash erase/program or
write the cached 1 MiB back over a larger CRT. Extended games need their own
disk-save path. Ordinary 1 MiB EasyFlash keeps its existing EAPI behavior.

## Existing implementation and validation references

The existing implementation is already public in our broader contribution:

- [EasyFlash format and implementation notes](https://codeberg.org/MeanHamster/KungFuFlash2/src/commit/8b3f5af8506abb5453b9752062d157c6aa465df8/docs/EASYFLASH-ROM.md).
- [Implementation commit](https://codeberg.org/MeanHamster/KungFuFlash2/commit/fdf2f101ea56a2065d2da7b0df837f18f8a2d25b).
- [Public format, owner-free diagnostic generator, and VICE patch](https://github.com/ziggystar12/MHS-GAME-SUPPORT/pull/1).

That reference implementation shares our Magic Desk cache and KFF2 DMA handler;
it does not already implement the simpler integration proposed here. Its
published software checks cover complete and sparse images, bank boundaries
63/64/127/128/255, repeated refills, controls, IO2 RAM, malformed files,
ordinary EAPI retention, and failed SD recovery. The diagnostic generator's
1/2/4 MiB geometry and every bank marker were checked again on November 1, 2026.

An adaptation to the selected shared cache should repeat the relevant regression
tests, build within KFF2's existing memory limits, and receive targeted PAL/NTSC
physical tests of the resulting firmware, including bank thrashing, reset,
mode changes, and SD failures. That integration work has its own validation
boundary; our existing released implementation already has physical acceptance.

Would you be open to adding this ROM-only EasyFlash adapter alongside Magic
Desk 16 once the shared cache interface is settled?
