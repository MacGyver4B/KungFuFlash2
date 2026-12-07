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
* REU image (REU, G64)

## REU Emulation

Kung Fu Flash 2 can emulate a 1 Mb REU (RAM Expansion Unit) simultaneously with disk drive emulation.
The REU is enabled in the settings menu (F5) and active when:

* A program is executed using the default option (RETURN)
* A disk image or directory is mounted using "Mount" in the file options menu (SHIFT+RETURN)
* BASIC is started via F6 (C128) or F7 (C64) in the launcher
* Loading and saving of 1 MB REU images. Autoload can be enabled in the settings menu (F5) and the image currently loaded in memory is always displayed at the top. The REU content can be saved after pushing the menu button.

The REU will not be active when emulating cartridges (CRT files)

### G64 images in the REU

A G64 disk image can be loaded into the REU like a REU image. When the REU holds a G64 image
(it starts with `GCR-1541`), saving writes only the logical G64 length calculated from the G64
header instead of the full 1 MB, and new files get the extension `.g64`.

### REU commands

When the disk drive emulation is active, the REU can be controlled from the C64 via the command
channel of the KFF2 drive (e.g. `OPEN 15,11,15,"R-I"`). Names are relative to the current directory
of the drive.

| Command | Function |
|---|---|
| `R-I` | Info, answer in the status channel: `00,KFF2,<version>,<reu>,<reukb>,<dirty>,<length>,<name>`. `reu` 1 = enabled, `dirty` 1 = changed since loading/saving, `length` = G64 length (0 = no G64), `name` = connected image (without path if the line would exceed 80 characters) |
| `R-L:name` | Load a REU or G64 image into the REU and connect it |
| `R-S` | Save the REU back to the connected image |
| `R-S:name` | Save the REU to a new file and connect it, `R-S:@name` overwrites an existing file |

Status codes: `00` OK, `25` write error, `34` missing name, `62` file not found, `63` file exists,
`64` not a REU/G64 file, `74` REU disabled. Firmware without these commands answers `00, OK` or
`73,...` instead of the `R-I` line.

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
