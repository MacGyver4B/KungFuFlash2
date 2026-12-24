#!/bin/sh
# Build RFDC (needs xa and python3; c1541 from VICE for rfdc1541.d64).
#
#   ./build.sh          rfdc1541.prg, rfdc1541-format.prg, rfdc1541-deepclean.prg, rfdc1541.d64
#   ./build.sh diag     also the diagnostic builds (see README.md, Diagnostic builds):
#                       rfdc1541-measure.prg, rfdc1541-time.prg, rfdc1541-diag.prg,
#                       rfdc1541-deepclean-seam.prg,
#                       dump1541.prg, pafenster.prg
#
# Output in $OUT (default /tmp/rfdc-build), never in the source tree. STAMP
# (default: now, YYMMDD-HHMM) is shown in the title lines of the programs.
set -e
R=$(cd "$(dirname "$0")" && pwd)
O=${OUT:-/tmp/rfdc-build}
rm -rf "$O"; mkdir -p "$O"; cd "$O"
cp "$R"/c64/*.inc "$R"/c64/format.a65 "$R"/c64/dump1541.a65 "$R"/c64/pafenster.a65 "$R"/c64/copy/* "$R"/drive/w3fmt.inc .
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
python3 -I -c "import sys; b=open('w3t.bin','rb').read(); sys.exit(0 if b[775:777]==bytes([0,0xf0]) else 'w3t.bin - flag for mrev not at \$0307 (k3write sets it)')"
size_is w3t.bin 1466
python3 -I mktab.py > /dev/null         # tables.bin
python3 -I mkw.py > /dev/null           # sendtab.bin, wtab.inc

# C64 programs (the copier contains the format part, built with -DKOPIE)
if [ -n "$MITFMT" ]; then                       # test build - format in the write job (2.c7),
                                                # FWAIT=n - wait n x 1.3 ms before each format
x -DKOPIE=1 -o kfmt.bin format.a65
x -DMITFMT=1 ${FWAIT:+-DFWAIT=$FWAIT} -l rfdc1541.lab -o rfdc1541.prg copy.a65
else
x -DKOPIE=1 -DKFORMAT=1 -o kfmt.bin format.a65   # own format pass (no format in the write job)
x -l rfdc1541.lab -o rfdc1541.prg copy.a65
fi
x -DWERKZEUG=1 -o rfdc1541-format.prg format.a65
x -DDEEPCLEAN=1 -DWERKZEUG=1 -o rfdc1541-deepclean.prg format.a65

if [ "$1" = diag ]; then
    x -DNAHTLOG=1 -o sfn.bin "$R/drive/quickformat.a65"
    size_max sfn.bin $((0x7d0 - 0x300))
    x -DNOWP=1 -DMESS=1 -o w3mess.bin "$R/drive/w3drv.a65"
    size_is w3mess.bin 1440
    x -DMESS=1 -o rfdc1541-measure.prg copy.a65
    x -DZEIT=1 -o rfdc1541-time.prg copy.a65
    x -DLASTTR=40 -DDIAG=1 -l n3drv-diag.lab -o n3drv-diag.bin "$R/drive/n3drv.a65"
    size_max n3drv-diag.bin 251        # $05FB- is the track mask
    FH=$(python3 -I -c "import re;print(int(re.search(r'^fh, 0x([0-9a-f]+)',open('n3drv-diag.lab').read(),re.M).group(1),16))")
    x -DFH=$FH -o n3diag.bin "$R/drive/n3diag.a65"
    size_max n3diag.bin 128
    x -DDIAG=1 -o rfdc1541-diag.prg copy.a65
    x -DDEEPCLEAN=1 -DWERKZEUG=1 -DNAHTLOG=1 -o rfdc1541-deepclean-seam.prg format.a65
    x -o dump1541.prg dump1541.a65
    x -o padrv.bin "$R/drive/padrv.a65"
    size_max padrv.bin 512
    x -o pafenster.prg pafenster.a65
fi
ls -l "$O"/*.prg

# rfdc1541.d64 - the three tools on one disk
C=${C1541:-$(command -v c1541 || true)}
if [ -n "$C" ]; then
    rm -f rfdc1541.d64
    "$C" -format "rfdc1541,rf" d64 rfdc1541.d64 -write rfdc1541.prg rfdc1541 \
        -write rfdc1541-format.prg rfdc1541-format -write rfdc1541-deepclean.prg rfdc1541-deepclean \
        > /dev/null 2>&1 || { echo "c1541 failed: rfdc1541.d64" >&2; exit 1; }
    ls -l rfdc1541.d64
else
    echo "c1541 not found - no rfdc1541.d64" >&2
fi
