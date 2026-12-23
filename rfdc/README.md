# RFDC – REU Fast Disk Copy

A fast 1541 disk copier for one drive without a parallel cable. It uses an REU
(KFF2, 1750, Ultimate or larger) to hold the whole disk, and the KFF2 to save and
load disk images (D64/G64) on the SD card. User manual: [MANUAL.md](MANUAL.md).

| Program | Source | Purpose |
|---|---|---|
| `rfdc1541.prg` | `c64/copy/copy.a65` | copy a disk, save/load/write images |
| `rfdc1541-format.prg` | `c64/format.a65 -DWERKZEUG` | quick format with verify |
| `rfdc1541-deepclean.prg` | `c64/format.a65 -DWERKZEUG -DDEEPCLEAN` | erase tracks 1-40.5, then format and rate the disk |

The KFF2 side is in `../firmware` (REU commands `R-I/R-L/R-S`, RFDC commands
`R-G/R-A/R-N/R-M`, conversion in the utility `g64conv.r.arm`).

## Building

`make` (or `./build.sh`) needs `xa` and `python3`; `c1541` from VICE for `rfdc1541.d64`.
The output goes to `/tmp/rfdc-build` (`OUT=...`), never into the source tree.
`STAMP=YYMMDD-HHMM` sets the build stamp shown in the title lines (default: now).
For the KFF2 put `rfdc1541.prg`, `rfdc1541-format.prg` and `rfdc1541-deepclean.prg` into
`/utilities` on the SD card.

## Diagnostic builds

`make diag` (or `./build.sh diag`) also builds:

| Program | Shows |
|---|---|
| `rfdc1541-measure.prg` | per track: time from the last track to the job start, per sector the syncs until the matching header and the time from receiving the block to the end of writing. **Writes these values into the last sector written on each track of the target disk** – the copy is no longer exact; for diagnosis only. Read the values back with RFDC and evaluate the sector bytes (table at `$0488`, layout in `drive/w3drv.a65`). |
| `rfdc1541-time.prg` | as `rfdc1541.prg`, at the end the time per track in 10 ms. Changes nothing on the disk. |
| `rfdc1541-diag.prg` | as `rfdc1541.prg`, with a watchdog while reading (CIA 2 TOD alarm, NMI; the CIA 2 timers keep measuring the time): if a track takes longer than about 5 s it shows the track, the bytes received of the expected ones (hex), the PC and the bus lines (`$DD00`). 0 bytes = the 1541 never sent; some bytes = the C64 lost the timing. The drive part (`drive/n3diag.a65`, at `$0180`) records the first byte after each sync that is neither `$52` nor `$55`; after 50 such syncs it sends 16 of them plus `DSKCNT` and `ACR2`, shown as FIRST BYTES. The watchdog is restarted outside the timed receive loop; the code from the write part on lies exactly one page later than in `rfdc1541.prg`, so the timed loops keep their page layout. |
| `rfdc1541-deepclean-seam.prg` | deep clean of tracks 1-10.5 only, then the seam corrections per track (L = run-out too long, S = too short, ? = unclear, V = verify) and the run-out per zone. |
| `dump1541.prg` | saves the state of a hanging 1541 (RAM, VIAs, error channel) to the device it was loaded from, without resetting the drive (see MANUAL.md). |

## Lessons learned

Things that were not obvious and cost time. The source comments point to them
where the code depends on them.

### 1541 hardware and DOS

- **VIA2 port A latch.** The DOS runs `$1C01` with the input latch on (ACR `$1C0B`
  = `$41`): the port holds the first byte after the previous read of `$1C01`. RFDC
  keeps it on and works with it - n3drv, w3drv and p36 read `$1C01` right after the
  end of a sync (arms the latch), read every byte they skip, and n3drv lets two BYTE
  READYs pass unread before its send loop, so the loop (started by byte k+2) reads
  byte k from the latch; the timed loop itself is unchanged. Without the latch
  (`$40`, RFDC up to 2.c7) the byte is stable only half a bit cell after BYTE READY
  (1541 with discrete logic, see the 1541 maintenance manual, and the Ultimate) -
  too short for `bvc` + `ldy`; only the 1541-II (gate array) held it long enough.
  VICE shows the latch only with an exact latch emulation (our VICE fork); it holds
  the byte for the whole byte time, so the missing latch was not visible there.
- **Tracks 36-40 and the density.** The DOS calculates a wrong zone for tracks
  36-40 (`$F24B` returns `X = $FE`), so a job there runs with density 2 instead of 0
  and `$43` (sectors) is invalid. RFDC sets density and sector count itself. A track
  36 written with density 2 is read back by the DOS, but not by TransWarp; VICE does
  not show the difference.
- **Stepper only with the motor running.** The stepper is powered only while the
  motor runs; a bump before switching the motor on moves nothing. Motor first, then
  phase 0 and 88 half steps outwards (as the DOS at `$F37C`).
- **Motor and LED state.** The DOS keeps its own idea of the motor in `$20`. A drive
  module that switches the motor off leaves the DOS reading without spin-up
  (`21, READ ERROR`). The modules restore motor/LED as they found them (`$01BA`).
- **Do not trust the head position of the DOS** (`$22`) after own code moved the head,
  and not near the inner stop: some heads hit it beyond track 41 and lose steps. Deep
  clean erases up to 40.5 and always ends with a bump.
- **Job start.** Write the track (`$0A`) and the job code (`$02`) in two separate M-W
  commands. With one M-W the job can start with the track of the previous job.
- **Step rate.** A faster DOS IRQ (`$1C07 = $20`, 8.2 ms instead of 15 ms, as TransWarp)
  saves ~53 ms per track. `$1C07` is also the base of the step time (`$1C07 - $5F`).
  SpeedDOS steps faster itself (`$5F = $14` instead of 4, settle 2 IRQs instead of 5);
  together with `$1C07 = $20` that gives ~3 ms per step, which the mechanics do not manage.
  RFDC therefore sets `$1C07` only when the ROM has the CBM values (`$F2AD` = 4,
  `$FA48` = 5); SpeedDOS and unknown DOS versions keep their own step rate. Format and
  deepclean never change it.
- **VIA1 timer 1.** The DOS uses T1 as one-shot timer (sync search, serial bus on the
  1541-II). Left free running after a measurement, the 1541 accepts no more commands.
- **Ending a drive module.** Returning into the DOS after the write job left the 1541
  deaf to commands; the write module ends with a restart like `UJ`. The C64 then has
  to wait for the restart: a Kernal command that hits it hangs without a time limit.
  RFDC probes ATN (the 1541 acknowledges it in hardware once the DOS has set the port
  direction): first wait until the acknowledge stops (restart begins; the 1541 still
  writes up to ~1 s after the last block), then a fixed ~1.2 s for the DOS
  initialisation, then wait for the acknowledge again. A "DOS ready" probe with ATN
  and no byte reports ready too early.
- **After a restart** the DOS knows neither head position nor disk: send `I0` before
  the next job.
- **Write protect after a disk change.** Wait ~3 s after closing the lever until the
  write protect light barrier is stable.
- **BAM after an own format.** After `I0` the DOS format mark is wrong (error 73 on
  every write). Set `$0101` and `$0702` to `A`, then write the BAM with `U2`.

### Writing a track (format, seam)

- **Lead-in and run-out.** Without them a rest of the old track (up to ~20 bytes)
  stays between the end and the start of a track; an old sync and header there cause
  read errors depending on what was on the disk before. The track is written with a
  `$55` lead-in, and the run-out overwrites the start of its own lead-in.
- **Seam position.** The run-out ends `NAHTAB` bytes before the sync of sector 0,
  calculated with the fastest measured revolution. With 10 bytes the track end ran
  into that sync now and then on real drives; 18 works.
- **Seam correction step.** After writing, the seam check reads the next syncs and
  corrects the run-out in steps of `NSCHR` bytes. With 16 bytes the run-out swung
  between too long and too short on real drives; 4 works.
- **Weak bits.** Switching the write current off leaves weak bits. If the seam lands in
  the sync of sector 0 it can split it (the check reports "too short") or erase it
  ("too long") with the same run-out. VICE does not emulate weak bits – seam problems
  show only on real drives.
- **Interleave 3** needs a window `W = 3E/S - 346*E/C` of at least 21 300 us with 3 bytes
  per mark (reserve on a real drive at 300 rpm 0.9-1.6 ms). RFDC chooses interleave 3
  per zone by the measured speed, else 4.
- **Sector order.** The verify table and the send order follow the sector order of the
  target as RFDC formats it (sector 0, 1, 2 ...), not the order of the source; else
  nearly every block waits for a whole revolution.

### C64 side

- **Timing.** The jiffy clock stops while the Kernal works on the serial bus. Times are
  measured with CIA 2 (timer A divides to 10 ms, timer B counts the underflows).
- **Handshake before slow transfers.** The drive sends bits only when the C64 listens
  (DATA released); else bits get lost while the C64 is busy (REU, tables).
- **Keyboard buffer.** Flush it before every question; a key left in the buffer started
  another copy.

### Tools

- **xa.** A colon in a comment acts as a statement separator – keep comments free of
  colons. xa may exit with 0 on errors; `build.sh` checks its output.
- **VICE as test bench.** Switch off the speed wobble (`-drive8wobblefrequency 0
  -drive8wobbleamplitude 0`), avoid monitor access during a run (it changes the timing)
  and use test switches instead of key presses. Kill old emulator instances before a
  run. Watchpoints do not stop on REU DMA.
- **G64 vs. P64 in VICE.** With a G64 the speed does not change the number of bytes per
  track; questions about speed and seams need a P64 (or real hardware). `c1541` cannot
  read a sector that crosses position 0 of a P64 track.
- **Verify the measuring aids.** A diagnostic change can change the flow it measures
  (flags, skipped blocks); check its effect on its own first.
- **Byte-exact builds.** Cleaning up or translating the sources is checked by building
  with a fixed `STAMP` and comparing all programs byte for byte with the previous build.
