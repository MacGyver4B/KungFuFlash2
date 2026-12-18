#!/bin/sh
# package.sh - firmware update and utilities folder in one zip for the SD card
#
#   ./package.sh       -> $OUT/kff2-<version>-<stamp>.zip with
#                         kungfuflash_v<version>.upd   (select it in the launcher to update;
#                                                       the firmware only checks the extension
#                                                       and the size, so the name is lower case)
#                         utilities/                   (copy to /utilities/ on the SD card:
#                                                       g64conv.r.arm, dirsort.arm,
#                                                       RFDC1541 and RFDC1581)
#
# version=... as for make (default 2.XX). Scheme 2.<letter><base>: 2 = KFF2, the letter
# counts our versions (b, c, d ...), the digit is Holger's base version (7) - e.g. 2.c7. STAMP (default: now, YYMMDD-HHMM) is used for
# the zip name and the RFDC title lines. Output in $OUT (default /tmp/kff2-package),
# never in the source tree. Needs the tools of firmware/, launcher/ and rfdc/ (arm-none-eabi,
# cc65, xa, python3) and zip.
set -e
R=$(cd "$(dirname "$0")" && pwd)
O=${OUT:-/tmp/kff2-package}
V=${version:-2.XX}
STAMP=${STAMP:-$(date +%y%m%d-%H%M)}
export STAMP

mkdir -p "$O"
L="$O/build.log"                        # compiler output, shown only on an error
{ make -s -C "$R/firmware" version="$V" && make -s -C "$R/firmware/utilities" &&
  OUT="$O/rfdc" "$R/rfdc/build.sh" && OUT="$O/rfdc1581" "$R/rfdc1581/build.sh"; } >"$L" 2>&1 || { tail -n 40 "$L"; exit 1; }
grep '^check_flash_code' "$L" || true

LV=$(echo "$V" | tr 'A-Z' 'a-z')
P="$O/kff2-$LV-$STAMP"
rm -rf "$P" "$P.zip"
mkdir -p "$P/utilities"
cp "$R/firmware/build/KungFuFlash_v$V.upd" "$P/kungfuflash_v$LV.upd"
cp "$R/firmware/utilities/build/g64conv.r.arm" "$R/firmware/utilities/build/dirsort.arm" "$P/utilities/"
cp "$O/rfdc/rfdc1541.prg" "$O/rfdc/rfdc1541-format.prg" "$O/rfdc/rfdc1541-deepclean.prg" \
   "$O/rfdc1581/rfdc1581.prg" "$O/rfdc1581/rfdc1581-format.prg" "$P/utilities/"
(cd "$P" && zip -q -r "$P.zip" .)
echo "$P.zip"
unzip -l "$P.zip" | sed -n '4,$p'
