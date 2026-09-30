# Portable MPE packages

One MGC1 `.MPE` can carry the native runtimes for both TeensyROM and KFF2.
The processors still execute different compiled modules. Each firmware selects
its own module and C64 receiver, while byte-identical game content is stored
once. A title needs an implemented and qualified engine for each device.

The existing Teensy module remains `engine.mvm`. KFF2 adds three raw directory
members:

| Member | Contents |
| --- | --- |
| `targets/kff2/target.bin` | 128-byte MPT1 target manifest |
| `targets/kff2/client.prg` | C64 receiver at load address `$0801` |
| `targets/kff2/engine.kfm` | STM32 native module, KFM1 ABI 8 |

The manifest points to the KFF2 content member. This is an existing matching
member when possible, or `targets/kff2/game.bin` when conversion data differs.
Content uses independently CRC-checked 4 KiB raw/LZ4 blocks. Save files retain
their existing external paths.

All manifest integers are little endian:

| Byte | Field |
| --- | --- |
| 0 | `MPT1` magic |
| 4, 6 | Version 1 and header length 128, 16-bit fields |
| 8, 12 | KFF2 platform tag `0x3246464B` and KFM ABI 8 |
| 16 | Zero-padded game identity, 16 bytes |
| 32 | Zero-padded content path, 64 bytes |
| 96 | Zero-padded minimum firmware description, 16 bytes |
| 112 | Twelve reserved zero bytes |
| 124 | CRC32 of the manifest with this field zero |

The reader validates the existing MGC1 boot/descriptor/directory CRCs, ordered
safe member names, contiguous file bounds and block indexes. It checks the
target CPU, ABI and identity, the target-manifest CRC, the C64 load address,
module bounds and entry point, and both executable CRCs before execution.
Each decoded content block must pass its CRC before reaching the engine.
Legacy `DOOMVM`/`DOOM` and `SCI0VM`/`SQ3` title aliases remain admitted.

Native modules are trusted code. These checks detect malformed packages and
corruption; they do not sandbox modules. Legacy KFP1 v1/v2 remains accepted.
MGC1 files without a KFF2 target are rejected without starting a foreign module.

The current KFF2 catalog stays with Doom, Larry 2, Space Quest III, Loom and
Monkey Island. Adding the common package does not create remaining device
ports. The firmware host, format reader and immutable transfer-address table
are included here; engine/renderer implementations and commercial game data
are outside this contribution.

`npm test` generates synthetic packages and runs the production C reader. The
cases cover shared/different content, raw/compressed blocks, title aliases,
legacy packages, missing targets, wrong CPU/ABI/title, native entry bounds,
bad directory/header data, truncated files and corrupt game blocks.
