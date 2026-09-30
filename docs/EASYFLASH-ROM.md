# Experimental 2 MiB / 4 MiB EasyFlash ROM extension

| Size | 16 KiB banks | `$DE00` bank bits |
| --- | --- | --- |
| 1 MiB | 64 | 0–5 |
| 2 MiB | 128 | 0–6 |
| 4 MiB | 256 | 0–7 |

`$DE02` retains ordinary EasyFlash controls. `$DF00–$DFFF` retains its 256-byte
IO2 RAM. Reset starts at bank 0 with the usual cartridge boot mapping.

CRT type 32 uses paired 8 KiB CHIP packets at `$8000` and `$A000`; `$E000`
is also accepted for ROMH. CHIP types ROM and FLASH supply initial ROM data.
The existing 16-bit CHIP bank field carries banks 0–255. The highest bank
selects capacity: 0–63 is 1 MiB, 64–127 is 2 MiB, and 128–255 is 4 MiB.
Sparse images need a packet in the intended bank range to preserve their capacity.
Missing halves read as erased ROM; duplicates and out-of-range banks fail.

KFF2 retains 64 banks in RAM and refills the others from SD while holding the
C64 with `/DMA`. Controls survive the refill. A read failure disables the
cartridge and returns to the menu. Type 85 uses the shared cache with its own
controls. Indexes occupy spare SRAM2; the full 4 MiB image is never allocated
in cartridge RAM.

The extended images are ROM-only. They do not extend EAPI erase/program/save.
Extended images do not receive the ordinary EAPI replacement and must use disk
saves. Ordinary 1 MiB EasyFlash preserves the existing EAPI and USB path.

See the [public format proposal, diagnostic CRT generator and VICE patch](https://github.com/ziggystar12/MHS-GAME-SUPPORT/pull/1).
Stock VICE supports ordinary 1 MiB EasyFlash; the patch implements the extension.
The production EF/EF3 callbacks and loader pass complete and sparse fixture
checks. Mean Hamster firmware 2.H17 was reported working on KFF2; that report
does not establish a particular 2/4 MiB CRT test. Physical validation of this
contribution's updater and the extension remains pending.

Run `npm test` and `npm run build` from this repository's root. Tests cover
banks 63/64/127/128/255, repeated refills, ROM windows, controls, IO2 RAM,
malformed files, ordinary EAPI retention and failed SD recovery.

Games need an EasyFlash build; changing a Magic Desk CRT header is insufficient.
The AGI packer needs a separate address/logic-flag change before using 4 MiB,
because its current native-IF flag uses address bit 21.
