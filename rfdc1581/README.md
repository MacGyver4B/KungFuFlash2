# RFDC1581 - REU Fast Disk Copy for the 1581

Copier and format tool for the Commodore 1581, the counterpart of RFDC (1541) in `rfdc/`.
One source, two programs:

| File | Build | Purpose |
|---|---|---|
| `rfdc1581.prg` | `rfdc1581.a65` | copy a disk: 1581 -> D81 in the REU -> 1581; images via the KFF2 |
| `rfdc1581-format.prg` | `rfdc1581.a65 -DFORMAT=1` | format a disk (name and ID), no REU needed |

`./build.sh` (needs `xa` and `python3`) writes both to `$OUT` (default
`/tmp/rfdc1581-build`). `STAMP` (default: now, YYMMDD-HHMM) is shown in the title line.
For the KFF2 put both into `/utilities/` on the SD card (`package.sh` in the main folder
does this).

## Use

- The 1581 is found on 8-11 (its DOS message after `UI` contains "1581"), the KFF2 with
  `R-I` on the load device or 12. A KFF2 with an older firmware is reported
  ("KFF2 FIRMWARE TOO OLD - NO SD AND IMAGE FUNCTIONS"); copying works without it.
- The copier needs an REU of at least 1 MB: the D81 lies in the REU from 0, its error
  table from 819200.
- Keys as RFDC: any key reads the source, `I` writes an image (from SD with the KFF2, else
  what is in the REU), `S` saves the D81 to `/RFDC/` on the SD card, after a copy SPACE
  writes another copy, `N` reads a new source, RUN/STOP ends (reset of the C64).
- In the KFF2 menu (SHIFT+RETURN on a `.D81`) "Write to disk (RFDC1581)" writes the image:
  the firmware loads the D81 into the REU and leaves a job at `$0C9000` ("AUTO", drive,
  length of the name, name); RFDC1581 only asks for the target disk - SPACE confirms it
  and writes at once, the fastest way (smart, tracks used in the BAM of the image). After
  writing SPACE writes another disk without a further question, RUN/STOP returns to the
  menu with `R-M`. Started without an image, the program asks F / S as before.
- Write protection is checked before writing or formatting.
- Before the first bus access the programs wait until 3 s after the C64 reset: a drive
  that is addressed while it still starts up misses ATN and blocks the bus.

## Limits

- Reading needs a PAL C64 (the read frames are timed for PAL); writing and formatting
  work on PAL and NTSC.
- Tested in VICE only (x64sc, 1581 true drive), not on a real 1581.
- `crr.inc` (receive, read) and `txtab.inc` (send tables, write) are the measured and
  tested files; the generators in this folder are for the other tables.
