# Experimental 2 MiB / 4 MiB EasyFlash ROM extension

| Size | 16 KiB banks | `$DE00` bank bits |
| --- | --- | --- |
| 1 MiB | 64 | 0–5 |
| 2 MiB | 128 | 0–6 |
| 4 MiB | 256 | 0–7 |

`$DE02` retains ordinary EasyFlash controls. `$DF00–$DFFF` retains its 256-byte
IO2 RAM. Reset starts at bank 0 with the usual cartridge boot mapping.

CRT type 32 uses two 8 KiB CHIP packets per bank at `$8000` and `$A000`.
The existing 16-bit CHIP bank field carries banks 0–255. The highest bank
selects capacity: 0–63 is 1 MiB, 64–127 is 2 MiB, and 128–255 is 4 MiB.
Sparse images need a packet in the final bank to preserve their capacity.
Missing halves read as erased ROM; duplicates and out-of-range banks fail.

KFF2 retains 64 banks in RAM and refills the others from SD while holding the
C64 with `/DMA`. Controls survive the refill. A read failure disables the
cartridge and returns to the menu. Type 85 uses the shared cache with its own
controls. Indexes occupy spare SRAM2; the full 4 MiB image is never allocated
in cartridge RAM.

The extended images are ROM-only. They do not extend EAPI erase/program/save.
The extended loader rejects images containing classic EAPI. Ordinary 1 MiB
EasyFlash preserves the existing EAPI and USB path.

See the [public format proposal, diagnostic CRT generator and VICE patch](https://github.com/ziggystar12/MHS-GAME-SUPPORT/pull/1).
Stock VICE supports ordinary 1 MiB EasyFlash; the patch implements the extension.
Production-loader and patched-emulator checks pass. Physical validation of
the newer extension remains pending.

Run `npm test` and `npm run build` from this repository's root. Tests cover
banks 63/64/127/128/255, repeated refills, ROM windows, controls, IO2 RAM,
malformed files, classic EAPI rejection and failed SD recovery.

Games need an EasyFlash build; changing a Magic Desk CRT header is insufficient.
The AGI packer needs a separate address/logic-flag change before using 4 MiB,
because its current native-IF flag uses address bit 21.
