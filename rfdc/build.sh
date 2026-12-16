#!/bin/sh
# Build RFDC (needs xa and python3; c1541 from VICE for rfdc.d64).
#
#   ./build.sh          rfdc.prg, rfdc-format.prg, rfdc-deepclean.prg, rfdc.d64
#   ./build.sh diag     also the diagnostic builds (see README.md, Diagnostic builds):
#                       rfdc-measure.prg, rfdc-time.prg, rfdc-deepclean-seam.prg,
#                       dump1541.prg
#
# Output in $OUT (default /tmp/rfdc-build), never in the source tree. STAMP
# (default: now, YYMMDD-HHMM) is shown in the title lines of the programs.
set -e
R=$(cd "$(dirname "$0")" && pwd)
O=${OUT:-/tmp/rfdc-build}
rm -rf "$O"; mkdir -p "$O"; cd "$O"
cp "$R"/c64/*.inc "$R"/c64/format.a65 "$R"/c64/dump1541.a65 "$R"/c64/copy/* "$R"/drive/w3fmt.inc .
printf '#define STAMP "%s"\n' "${STAMP:-$(date +%y%m%d-%H%M)}" > stamp.inc

# xa reports errors in its output but may still exit with 0
x() {
    xa "$@" > xa.log 2>&1 || true
    grep -v "Warning - Can't optimize" xa.log || true
    if grep -qi "error" xa.log; then echo "build error: $*" >&2; exit 1; fi
}
size_max() {
    python3 -I -c "import os,sys; n=os.path.getsize('$1'); sys.exit(0 if n <= $2 else 'size of $1: %d > $2' % n)"
}
size_is() {
    python3 -I -c "import os,sys; n=os.path.getsize('$1'); sys.exit(0 if n == $2 else 'size of $1: %d != $2' % n)"
}

# Drive code
x -o measure.bin "$R/drive/measure.a65"
x -o sf.bin "$R/drive/quickformat.a65"
size_max sf.bin $((0x7e0 - 0x300))
x -o dc.bin "$R/drive/deepclean.a65"
x -DLASTTR=40 -o n3drv.bin "$R/drive/n3drv.a65"
x -o p36.bin "$R/drive/p36.a65"
x -DNOWP=1 -o w3t.bin "$R/drive/w3drv.a65"
size_is w3t.bin 1466
python3 -I mktab.py > /dev/null         # tables.bin
python3 -I mkw.py > /dev/null           # sendtab.bin, wtab.inc

# C64 programs (the copier contains the format part, built with -DKOPIE)
x -DKOPIE=1 -o kfmt.bin format.a65
x -o rfdc.prg copy.a65
x -DWERKZEUG=1 -o rfdc-format.prg format.a65
x -DDEEPCLEAN=1 -DWERKZEUG=1 -o rfdc-deepclean.prg format.a65

if [ "$1" = diag ]; then
    x -DNAHTLOG=1 -o sfn.bin "$R/drive/quickformat.a65"
    size_max sfn.bin $((0x7d0 - 0x300))
    x -DNOWP=1 -DMESS=1 -o w3mess.bin "$R/drive/w3drv.a65"
    size_is w3mess.bin 1440
    x -DMESS=1 -o rfdc-measure.prg copy.a65
    x -DZEIT=1 -o rfdc-time.prg copy.a65
    x -DDEEPCLEAN=1 -DWERKZEUG=1 -DNAHTLOG=1 -o rfdc-deepclean-seam.prg format.a65
    x -o dump1541.prg dump1541.a65
fi
ls -l "$O"/*.prg

# rfdc.d64 - the three tools on one disk
C=${C1541:-$(command -v c1541 || true)}
if [ -n "$C" ]; then
    rm -f rfdc.d64
    "$C" -format "rfdc,rf" d64 rfdc.d64 -write rfdc.prg rfdc \
        -write rfdc-format.prg rfdc-format -write rfdc-deepclean.prg rfdc-deepclean \
        > /dev/null 2>&1 || { echo "c1541 failed: rfdc.d64" >&2; exit 1; }
    ls -l rfdc.d64
else
    echo "c1541 not found - no rfdc.d64" >&2
fi
