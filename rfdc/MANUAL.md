# RFDC – REU Fast Disk Copy – User Manual

RFDC copies 1541 disks with a single drive and no parallel cable. The whole
disk is read into the REU in one pass, so there is no disk swapping: insert
the source, then the target, done. With a Kung Fu Flash 2 (KFF2) RFDC can
also save the copy as an image on the SD card (D64 or G64) and write images
from the SD card back to disk – even straight from the KFF2 file menu.

The package contains four programs:

| Program | Purpose |
|---|---|
| `RFDC` | Disk copy, images (this manual, sections 2–6) |
| `RFDC-FORMAT` | Quick format (section 7) |
| `RFDC-DEEPCLEAN` | Erase a disk completely and check it (section 8) |
| `DUMP1541` | Diagnostics: saves the state of the 1541 to a file (section 9) |

## 1. Requirements

- C64 (or C128 in C64 mode) and a 1541 or 1541-II on device 8–11. Other
  drives (1571, 1581, SD2IEC …) are not supported.
- An REU with at least 512 KB: the Commodore 1750 (512 KB), the REU
  emulation of the KFF2, an Ultimate, or any larger REU. With less than
  512 KB (1700, 1764) RFDC stops with *REU TOO SMALL - 512K NEEDED*.
  Images (saving, loading, writing from the menu) need the KFF2.
- For images: a KFF2 with firmware 2.a7 or later, and on the SD card the
  folder `/utilities/` with `g64conv.r.arm` and `rfdc1541.prg`. `/RFDC/` is the
  default folder for images.

**Utility menu.** Programs in `/utilities/` carry a small table that the
KFF2 reads: `rfdc1541.prg` appears in the utility menu (F3) as *RFDC1541 copy* and
adds *Write to disk (RFDC1541)* to the file options (SHIFT+RETURN) of `.D64` and
`.G64` files. `rfdc1541-format.prg` and `rfdc1541-deepclean.prg` appear as
*RFDC1541 format* and *RFDC1541 deep clean*. Nothing has to be set up in the menu.

RFDC finds the devices by itself. It uses the first device of 8–11 that
reports "1541" in its DOS message (73 after `UI`, e.g. `CBM DOS V2.6 1541`).
Other drives (1571, 1581, SD2IEC …) and the KFF2 are skipped. Then it asks the
KFF2 (on the device RFDC was loaded from, else on 12) with `R-I`. RFDC waits
until 3 seconds after the reset of the C64 before it talks to a drive: started
right after power-on, a 1541 may still be starting up, and a drive addressed
then can block the serial bus.

A KFF2 with an older firmware does not know `R-I` and the image functions. RFDC
then copies without it (no images from or to SD) and shows
`KFF2 FIRMWARE TOO OLD - NO SD AND IMAGE FUNCTIONS`. RFDC shows what it found:

```
RFDC1541 - REU FAST DISKCOPY

1541 ON DEVICE 8, KFF2 ON 9
```

## 2. Copying a disk

After the start RFDC shows the main menu:

```
INSERT THE SOURCE DISK
F = FULL COPY, S = SMART (USED TRACKS)
I = WRITE AN IMAGE (SD OR REU)
RUN/STOP = EXIT
```

| Key | Effect |
|---|---|
| `F` | Full copy - every track is read and written. |
| `S` | Smart copy - only the tracks used in the BAM of the source are read and written; the other tracks are formatted empty. Faster for disks that are not full. |
| `I` | Writes an image instead of reading a disk (section 4). |
| `RUN/STOP` | Ends RFDC (reset). |

RFDC copies 35 tracks, or 40 if the source has tracks 36-40. It always formats
every track of the target with the ID of the source and always verifies.

The copy runs like this:

1. **Read.** The source disk is read into the REU. The border colour changes
   with every track. The head is moved to track 1 first (bump) only if the
   drive does not find track 18 at once.
2. **Target.** RFDC asks for the target disk:
   ```
   INSERT THE TARGET DISK - PRESS A KEY
   (RUN/STOP = ABORT)
   ```
   With KFF2, `S = SAVE AS IMAGE ON SD (NO WRITE)` saves the disk just read
   as an image without writing (section 3); the question then appears again.
   After the key RFDC waits 2 seconds (lever closed, write protection read).
   A write-protected disk is reported (`WRITE PROTECTED`) and RFDC asks again.
3. **Format.** `FORMATTING THE TARGET (ID ..)`: every track is formatted with
   the ID of the source - whatever was on the disk before, also an unformatted
   disk (about 16 seconds).
4. **Write and verify.** `WRITE IMAGE` - every track is written and checked in
   one more revolution (a checksum over every sector); `OK` is added when all
   tracks are written (about 41 seconds for a full disk).
5. **Verify result.** `VERIFY OK`, or the numbers of the tracks whose
   checksums did not match, followed by `FAILED`.

At the end:

```
DONE. PLEASE REMOVE THE DISK!

FOR ANOTHER COPY INSERT A DISK AND
PRESS SPACE.
N = NEW SOURCE
RUN/STOP = EXIT
S = SAVE AS IMAGE ON SD
```

- `SPACE` writes the same copy to another disk. Insert the disk first:
  `SPACE` confirms it, there is no further question. The source is not read
  again.
- `N` goes back to `INSERT THE SOURCE DISK` for a new source (or `I` for an image).
- `S` saves the copy as an image (section 3, KFF2 only).
- `RUN/STOP` ends RFDC.

If the target was aborted with RUN/STOP, RFDC shows `TARGET ABORTED - THE
DATA IS STILL IN THE REU.` – SPACE starts writing again.

## 3. Saving a disk as an image (KFF2)

Press `S` at the end of a copy:

```
SAVE (RETURN WITHOUT NAME = NO)
NAME WITHOUT .D64/.G64 (RFDC PICKS)
/RFDC/GAMES_DISK
```

- The name is already filled in with the disk name. Only letters, digits and
  `- + . _` are taken over; spaces become `_`. The C64 shows `_` as `←`
  (the key in the top left corner of the keyboard).
- Change the name with the cursor keys and DEL, up to 20 characters.
  Do not type an extension: RFDC picks it. If you type `.D64` or `.G64`
  anyway, it is left out.
- RETURN with an empty name saves nothing.
- The image goes to the folder `/RFDC/` on the SD card (created if missing).
- **D64** if the disk can be stored without loss (every sector found once,
  with valid header, ID and checksums). Otherwise **G64**, which keeps the
  sectors as they are on the disk (other IDs, checksum errors, missing
  sectors).
- If the name exists, RFDC adds `-2`, `-3` … `-9`.

The result is shown as `SAVED AS /RFDC/GAMES_DISK.D64` or `NOT SAVED` with the
message of the KFF2.

The question of the KFF2 menu whether a changed REU should be saved works
the same way (D64 if lossless, otherwise G64).

## 4. Writing an image to disk (key I)

Press `I` in the main menu. With a KFF2 RFDC asks for the image:

```
IMAGE (RETURN ON FOLDER = REU CONTENT)
/RFDC/
```

- Type the name of a D64 or G64 behind `/RFDC/`, or a full path
  (`/GAMES/ELITE.G64`). A D64 is converted to G64 by the KFF2.
- RETURN while only the folder is shown uses what is already in the REU:
  an image chosen in the KFF2 file menu with *Load* (G64), or the last copy.
- If the image cannot be loaded (`NOT LOADED 62,FILE NOT FOUND,00,00`), the
  message stays for two seconds, then RFDC asks again.
- If there is no image, RFDC shows `NO IMAGE IN THE REU` and returns to the
  main menu.

The disk ID is taken from the image (track 18). An image is always written
smart, without a question: a track whose data blocks are all empty (256 x $00,
as the RFDC format writes them) is only formatted, every other track is
written - whatever the BAM says, so the disk is the same as the image. Then
RFDC continues with step 2 of the copy (target, format, write, verify).

**Without a KFF2** there is no question: RFDC writes the copy that is in the
REU. RFDC keeps a small info block in the REU (ID and the copied tracks), so
an REU that was saved after a copy and restored later can be written again
with `I`.

## 5. Writing an image from the KFF2 menu

In the SD card browser of the KFF2, select a `.D64` or `.G64` file and press
SHIFT+RETURN. The file menu has one more entry (from the table in `rfdc1541.prg`):

```
Write to disk (RFDC1541)
```

The KFF2 loads the image into the REU and starts `/utilities/rfdc1541.prg` (a
D64 needs `/utilities/g64conv.r.arm`, otherwise the menu says *Utility
g64conv.r.arm missing in folder utilities*). RFDC uses the 1541 it finds on the bus - never the
KFF2 itself - and asks only one question:

```
WRITE IMAGE ELITE.G64
TO THE DISK IN DRIVE 8

INSERT THE TARGET DISK
SPACE = START
RUN/STOP = BACK TO THE KFF2 MENU
```

Insert the disk and press `SPACE` - this confirms the disk and starts at once.
RFDC formats every track, writes, verifies and shows the result. Tracks whose
data blocks are all empty (as the RFDC format writes them, 256 x $00) are only
formatted, the others are written in full - the copy is the same as the image,
whatever its BAM says. Then:

```
FOR ANOTHER COPY INSERT A DISK AND
PRESS SPACE.
RUN/STOP = BACK TO THE KFF2 MENU
```

`SPACE` writes the image to the next disk without a further question. The KFF2
menu shows the folder of the image again after RUN/STOP.

## 6. What is copied – limits

RFDC copies the data block of every sector exactly as it is on the disk (raw
GCR: data, block ID, checksum and the two fill bytes). Deliberate checksum
errors (error 23) and other block IDs (error 22) are kept. Tracks 36–40 are
copied too if the source has sector headers on track 36 (e.g. TransWarp
disks).

The track layout is rebuilt to the standard: RFDC formats every track while
writing, with the ID of the source. Not copied: odd headers (errors 20, 27,
29, wrong track numbers), sync and gap lengths, half tracks, data outside
the sector structure, non-standard track lengths and densities. Disks that
use such tricks for copy protection will not work as copies.

## 7. RFDC-FORMAT

A fast formatter for the 1541 – about 16 seconds for formatting with a check
of every track, about 26 seconds in total (measured in VICE).

Insert the disk before starting: RFDC-FORMAT shows `ALL DATA WILL BE LOST.`,
asks for name and ID and starts right after the ID – there is no extra
safety question.

1. `NAME (RETURN = 1541 FORMAT)` – disk name.
2. `ID (RETURN = 64)` – disk ID.
3. RFDC moves the head against the stop (bump), so it does not rely on the
   position the DOS remembers.
4. RFDC measures the drive speed on track 18 (`SPEED 300.05 RPM`). This is
   also a first check of the disk: if track 18 (BAM and directory) cannot be
   written and read, RFDC stops (`TRACK 18 FAILED - DISK DEFECTIVE`). A speed
   outside 295–305 rpm gives a note (`DRIVE SPEED OUTSIDE 295-305 RPM`); a
   speed that is too high or unstable is rejected (`FORMATTING NOT POSSIBLE`).
5. RFDC formats tracks 1 to 35, checks every track right after writing it,
   and writes the BAM and directory.
6. `ANOTHER DISK - INSERT IT, THEN Y` – format the next disk with the same
   settings (`N` ends).

## 8. RFDC-DEEPCLEAN

Erases a disk completely – tracks 1–40.5 including half tracks – and formats
it again. Use it for disks with leftovers of copy protections or old formats.
Like RFDC-FORMAT it starts right after name and ID, without a safety question.

1. Erase tracks 1–40.5 with half tracks, then
   move the head against the stop and back to track 18, so the position is
   known again.
2. Measure the speed on track 18 – first check of the disk, as in
   RFDC-FORMAT.
3. Format tracks 1 to 40 in one pass, each track checked right after writing.
4. Write BAM and directory (35 tracks).

A complete run takes about 100 seconds, most of it for erasing.

At the end RFDC-DEEPCLEAN rates the disk:

- `DISK USABLE (TRACKS 1-35 WITHOUT ERRORS)` or `DISK UNUSABLE`.
- `TRACKS 36-40 WITHOUT ERRORS TOO - ALSO FIT FOR 40 TRACKS.` or
  `TRACKS 36-40 WITH ERRORS (DOES NOT MATTER FOR 35 TRACKS).`

## 9. DUMP1541 – when the 1541 hangs

`DUMP1541` is a diagnostic program (`make diag`, see README.md).

If RFDC stops with a message like

```
1541 NOT RESPONDING (ERROR 05) AT $0B9F
```

or the 1541 does not react any more, reset the C64 **without** switching the
1541 off, and start `DUMP1541` from the same device RFDC was loaded from.
It reads the state of the 1541 (error channel, RAM, VIA registers) and saves
it as `1541DUMP0` … `1541DUMP9` on that device. Please send this file
together with a photo of the screen when you report a problem.

## 10. Messages

| Message | Meaning |
|---|---|
| `NO 1541 ON DEVICE 8-11` | No drive on 8–11 reports itself as a 1541. |
| `DRIVE 9 IS THE KFF2` | Write from the menu to a drive number the KFF2 uses. |
| `1541 NOT RESPONDING (ERROR nn) AT $xxxx` | The 1541 did not answer; see section 9. |
| `WRITE PROTECTED` | Remove the write protection or insert another disk. |
| `NO SYNC - DISK MISSING OR DEFECTIVE` | No disk in the drive, or the disk cannot be read. |
| `FORMATTING NOT POSSIBLE (SPEED TOO HIGH OR UNSTABLE)` | The drive speed is out of range; adjust the drive. |
| `TARGET ABORTED - THE DATA IS STILL IN THE REU.` | RUN/STOP at the target question; SPACE writes again. |
| `VERIFY 12 13 … FAILED` | The checksums of the listed tracks did not match the copy. |
| `NO IMAGE IN THE REU` | Key I without an image or copy in the REU. |
| `NOT LOADED` / `NOT SAVED` + KFF2 message | Image could not be loaded/saved, e.g. `62,FILE NOT FOUND`. |

## 11. Technical notes

For developers; the details are in the source code.

- REU use: capture of the disk from $60000 (track t at $60000 + t × $2000),
  verify capture from $B0000, info block at $5FF00, job from the KFF2 menu
  at $5FF40, return path at $5FF80. The G64 is built by the KFF2 at REU
  address 0.
- KFF2 commands on the command channel: `R-I` (info), `R-L:path` / `R-S:path`
  (load/save image, D64 is converted), `R-G` (capture → G64), `R-A`
  (G64 → capture), `R-N` (disk name of the G64), `R-M` (back to the menu).
- Building: `make` in this folder (needs `xa` and `python3`); the programs are
  written to `/tmp/rfdc-build`. `make diag` adds the diagnostic builds (README.md).
