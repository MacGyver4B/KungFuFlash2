# Kung Fu Flash 2

Cartridge for the Commodore 64 that packs a punch.

Kung Fu Flash 2 is the big brother of [Kung Fu Flash](https://codeberg.org/KimJorgensen/KungFuFlash). It has a faster microcontroller with more memory and I/O pins, allowing for additional functionality.

**Currently, this project is considered experimental**

![Kung Fu Flash 2 Launcher](pics/launcher.jpg)

Kung Fu Flash 2 can emulate different cartridge types, load PRG files and use disk ot tape images.
Just place your desired files and images on a FAT formatted microSD card and use the built-in launcher to execute them.

## Hardware

There are three buttons on the cartridge; a reset button, a menu button for starting the launcher, and a special button that is used e.g. by the freezer cartridges.

![Cartridge Case](pics/cartridge_case.jpg)

The form factor is similar to Kung Fu Flash and it should be possible to use the same cartridge cases.
It could be the Stumpy Cartridge Case from TFW8b or the 3D printed cartridge case designed by bigby, [see here](https://www.thingiverse.com/thing:4153414).

![Kung Fu Flash 2 PCB](pics/pcb_prototype.jpg)

The gerber files and BOM can be found [here](https://codeberg.org/KimJorgensen/KungFuFlash2/releases/tag/v2.00).

## Supported Cartridges

Emulation of cartridge memory sizes up to 4M ROM, 128k RAM and 32k EEPROM.
The following cartridge types are currently supported:

* Generic cartridge (8k, 16k, Ultimax)
* Action Replay v4.x/v5/v6
* KCS Power Cartridge
* Final Cartridge III(+)
* Simons' BASIC
* Fun Play, Power Play
* Super Games
* Ocean type 1
* Epyx Fastload
* Magic Formel 1.2/2.0
* C64 Game System, System 3
* WarpSpeed
* Dinamic
* Zaxxon, Super Zaxxon
* Magic Desk, Domark, HES Australia
* Super Snapshot v5
* Comal-80
* Ross
* EasyFlash
* Prophet64
* Freeze Frame
* Freeze Machine
* MACH 5
* Pagefox
* RGCD, Hucky
* Drean
* GMod2
* Magic Desk 16
* Magic Desk Plus
* DesTest Max-Switch (ID 0x6000)
* Kernal Emulation (ID 0x7000)
* C128 Generic cartridge (ID 0x8000, external function ROM)
* WarpSpeed 128

## Supported File Types

The following file types are currently supported:

* Cartridge (CRT)
* C64/C128 generic cartridge (ROM, BIN)
* SRAM image for CRT (RAM)
* EEPROM image for CRT (EEP)
* Disk image (D64, D71, D81)
* Disk change list (LST)
* Tape image (T64)
* Program (PRG, P00)
* Firmware update (UPD)
* Text document (TXT, NFO, 1ST)
* REU image (REU)

## REU Emulation

Kung Fu Flash 2 can emulate a 1 Mb REU (RAM Expansion Unit) simultaneously with disk drive emulation.
The REU is enabled in the settings menu (F5) and active when:

* A program is executed using the default option (RETURN)
* A disk image or directory is mounted using "Mount" in the file options menu (SHIFT+RETURN)
* BASIC is started via F6 (C128) or F7 (C64) in the launcher
* Loading and saving of 1 MB REU images. Autoload can be enabled in the settings menu (F5) and the image currently loaded in memory is always displayed at the top. The REU content can be saved after pushing the menu button.

The REU will not be active when emulating cartridges (CRT files)

### G64 and D64 images in the REU

A G64 disk image can be loaded into the REU like a REU image. When the REU holds a G64 image
(it starts with `GCR-1541`), saving writes only the logical G64 length calculated from the G64
header instead of the full 1 MB.

A D64 image (35 or 40 tracks, with or without error table) is converted to a G64 when it is
loaded into the REU. When the REU content is saved after pushing the menu button, a G64 that can
be converted without loss (every sector found once with valid header, ID and checksums) is saved
as `.d64`, otherwise as `.g64`. The conversion needs `g64conv.r.arm` in `/utilities` (see Utilities).
A G64 is made write-ready for RFDC when it is loaded: every block after a sync starts on a byte
boundary, as the 1541 reads it.

### REU commands

When the disk drive emulation is active, the REU can be controlled from the C64 via the command
channel of the KFF2 drive (e.g. `OPEN 15,8,15,"R-I"`). Names are relative to the current directory
of the drive, or a path (`R-S:/IMAGES/GAME.D64`); `R-S` creates the folder if needed.

| Command | Function |
|---|---|
| `R-I` | Info, answer in the status channel: `00,KFF2,<version>,<reu>,<reukb>,<dirty>,<length>,<name>`. `reu` 1 = enabled, `dirty` 1 = changed since loading/saving, `length` = G64 length (0 = no G64), `name` = connected image (without path if the line would exceed 80 characters) |
| `R-L:name` | Load a REU, G64, D64 or D81 image into the REU and connect it (D64 is converted to G64; a D81 is loaded as it is to the start of the REU, for RFDC1581) |
| `R-S` | Save the REU back to the connected image |
| `R-S:name` | Save the REU to a new file and connect it, `R-S:@name` overwrites an existing file. With the extension `.d64` the G64 in the REU is saved as D64, only if lossless; with `.d81` the D81 at the start of the REU is saved (819 200 bytes, 822 400 with the error table if it holds an error) |
| `R-G` | RFDC: build the G64 at the start of the REU from the RFDC capture |
| `R-A` | RFDC: turn the G64 at the start of the REU into the RFDC capture |
| `R-N` | RFDC: disk name of the G64 in the REU usable as a file name, answer `00,<NAME>` (`DISK` if there is none) |
| `R-M` | RFDC: back to the KFF2 menu, in the folder of the image written from the file options; the REU is not marked as changed |

Status codes: `00` OK, `25` write error, `31` unknown `R-` command or utility g64conv.r.arm
missing, `34` missing name, `62` file not found (`R-G`: no RFDC capture, `R-A`: no G64),
`63` file exists, `64` not a REU/G64/D64/D81 file (a D81 must have 819 200 or 822 400 bytes), `74` REU disabled,
`75` G64 cannot be saved as D64 without loss. Firmware without these commands answers `00, OK`
or `73,...` instead of the `R-I` line.

## Disk Device Numbers

The disk drive emulation answers on two device numbers:

* The permanent drive ID 12-30 (default 12), set in the settings menu (F5) under
  *Permanent drive ID*. The drive always answers on it.
* The secondary (floating) drive ID 8-11, set under *Secondary drive ID*:
  * `auto` (default): the first of 8, 9, 10, 11 on which no other device answers - 8 without a
    floppy, 9 with a floppy on 8 and so on; none if all four are in use. The settings show the
    current one, e.g. `auto (9)`. It is tested when a program is started or an image or directory
    is mounted, before the C64 is reset, and when the settings are opened. With an autostart of a
    PRG, D64 or D81 (no launcher) the C64 tests the bus itself after the drives have started up
    (about 2.6 s).
  * `8`-`11`: always this number. Only useful if no other device is switched on with it - else
    Kernal accesses go to the KFF2 and direct bus accesses (fast loaders) to the other device.

Programs are loaded from the secondary drive ID if there is one.

A program can find the device it was loaded from in `PEEK(186)`.

## Utilities

Rarely used functions are not part of the firmware but separate files in the folder `/utilities`
on the SD card (`*.arm`). They run in a memory area of the microcontroller that is otherwise
unused (SRD SRAM, 32 KB), so they take no memory from the firmware and can be updated without a
firmware update.

* `g64conv.r.arm` - D64 <-> G64 conversion for the REU (loading a D64 into the REU, saving as D64)
  and the RFDC functions (`R-G`, `R-A`, `R-N`, write-ready G64).
* `dirsort.arm` - *Sort directory* in the utility menu (F3). Without the file the entry is not shown.

A file name ending in `.r.arm` marks a resident utility: it is loaded at start-up and stays in
memory (for utilities the firmware itself uses). All others are loaded when they are used; renaming
a file changes this (it takes effect at the next start). A utility can add entries to the utility
menu (F3) and to the file options (SHIFT+RETURN), open files the firmware does not know (RETURN),
or convert an image before it is mounted from the menu (the converted copy is created in the same
folder and used from then on). The interface is described in `firmware/utility_api.h`; the files
are built in `firmware/utilities` (`make`).

C64 programs (`*.prg`) in `/utilities` can add entries to the utility menu (F3). Behind the
BASIC line (`SYS 2061`) the program carries a table that the firmware reads from the file:

```
$080D  JMP start
       "KFFU", version (1), number of entries (1)
       per entry: type (1), action (1), extensions (6, 0-padded), text (0-terminated, max. 24)
```

Type `U` with action `R` adds the text to the utility menu; the entry starts the program like a
program started with RETURN (disk drive emulation on, the current directory is `/utilities`).
Example (xa): `.byt "KFFU", 1, 1, "U", "R", 0, 0, 0, 0, 0, 0, "MY TOOL", 0`.

Type `F` with action `W` adds the text to the file options (SHIFT+RETURN) of files with one of the
given extensions (e.g. `"D64G64"`): the image is loaded into the REU, turned into the RFDC
capture (`R-A`) and the program is started with a job block in the REU (RFDC writes the image to
a disk). `R-M` returns to the folder of the image. Other types and actions are ignored.

## Date and Time

The KFF2 has a clock but no battery: it runs while the C64 is on (also over a reset) and is lost
when the C64 is switched off. Once set (for example by a utility), files written by the KFF2 get
the current date and time, otherwise 1 January 2025.

## USB Port

The USB port allows programs or disk images to be transferred from/to a PC using the EasyFlash 3 USB protocol.
The USB port is active when:

* The Kung Fu Flash 2 launcher is running
* A program is started using "Load" in the file options menu (SHIFT+RETURN)
* BASIC is started via F7 in the launcher **and** REU emulation is disabled in the settings menu (F5)

Kung Fu Flash 2 shows up as a standard serial port when connected to a PC not requiring any custom drivers to be installed.
This means, however, that the EasyFlash 3 program on the PC side must be modified to support Kung Fu Flash.

The repository of the original Kung Fu Flash contains a modified version of [EasyFlash 3 USB Utilities](https://codeberg.org/KimJorgensen/KungFuFlash/src/branch/master/3rd_party/ef3utils)
and [EasyFlash 3 BBS](https://codeberg.org/KimJorgensen/KungFuFlash/src/branch/master/3rd_party/ef3bbs) which will also work with the Kung Fu Flash 2.

### SD Card Access from the PC

While the launcher runs, files can be copied to and from the SD card over USB with `ef3usb`
(`3rd_party/ef3utils`, a Kung Fu Flash version of the EasyFlash 3 USB Utilities, extended):

* `ef3usb <port> p file|pattern ... [sddir]` - copy files (`*` and `?` allowed) to the SD card;
  `sddir` is the last argument, missing folders are created. The launcher shows the new files
  afterwards.
* `ef3usb <port> g path [file]` - copy a file from the SD card.
* `ef3usb <port> d sd|sdr [dir]` - list a folder (`sdr`: with subfolders).
* `ef3usb <port> u [KB] [chunk]` - test the USB path.

Paths are relative to the launcher folder or absolute (`/...`). The port is the serial port
(e.g. `COM4`, `/dev/ttyACM0`) or `host:port` for TCP (e.g. `localhost:6464` for VICE).

## Firmware Update

Just place the KungFuFlash_v2.xx.upd file on the SD card and select the file in the launcher to initiate the firmware update.
The newest firmware can be found [here](https://codeberg.org/KimJorgensen/KungFuFlash2/releases/).

For initial firmware installation, [see here](firmware/README.md).

## Limitations

Kung Fu Flash 2 is a so called Software Defined Cartridge where a fast microcontroller emulates cartridge hardware in software.
This makes it extremely flexible, allowing different cartridge types to be supported at a relative low cost.

However, it can be challenging to get the C64 bus timing correct in software and in some places the timing is very close to the limit.
Even though Kung Fu Flash 2 has been tested on different models of the Commodore 64, there is a chance that it doesn't work correctly on your specific model, or requires [phi2 offset adjustment](firmware/README.md#diagnostic).
Use it at your own risk!

Kung Fu Flash 2 will work with the PAL and NTSC version of the Commodore 64 or Commodore 128.

Disk drive emulation is using kernal vectors and will not work with fast loaders or software that uses direct hardware access which a lot of games does.
Currently REL files are not supported and only a subset of the Commodore DOS commands are supported.

## Thanks

Kung Fu Flash 2 was based on or uses other open source projects:

* [Kung Fu Flash](https://codeberg.org/KimJorgensen/KungFuFlash)
* [EasyFlash 3](https://bitbucket.org/skoe/easyflash) by Thomas Giesel
* [Draco Browser](https://csdb.dk/release/?id=89910) by Sascha Bader
* [fatfs-stm32](https://github.com/colosimo/fatfs-stm32) by Aurelio Colosimo
* [FatFs](http://elm-chan.org/fsw/ff/00index_e.html) by ChaN
* [libusb_stm32](https://github.com/dmitrystu/libusb_stm32) by Dmitry Filimonchuk
* [OpenC64Cart](https://github.com/SukkoPera/OpenC64Cart) by Giorgioggì
* [Disk2easyflash](https://csdb.dk/release/?id=150323) by ALeX Kazik

and a few others. Please check the individual files for their license.
