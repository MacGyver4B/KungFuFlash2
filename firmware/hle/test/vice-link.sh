#!/bin/sh
# Link an x64sc with the KFF2 firmware library instead of the dummy of VICE.
#
#   VICEBUILD=~/build-kff2 ./vice-link.sh [output]
#
# VICEBUILD is a built VICE tree (branch kff2 of the VICE fork). The archive
# libc64cart.a is changed only for the link and restored afterwards; the
# result goes to <output> (default: $VICEBUILD/src/x64sc-kff2).
set -e
B=${VICEBUILD:?}
H=$(cd "$(dirname "$0")/.." && pwd)
OUT=${1:-$B/src/x64sc-kff2}
T=$(mktemp -d)
make -s -C "$H" >/dev/null
A=$B/src/c64/cart/libc64cart.a
cp "$A" $T/libc64cart.a
[ -f "$B/src/x64sc" ] && cp "$B/src/x64sc" $T/x64sc
(cd $T && ar x "$H/build/libkff2hle.a")
ar d "$A" kff2hle-dummy.o
ar r "$A" $T/firmware_hle.o $T/kff2hle_lib.o $T/launcher_bin.o
rm -f "$B/src/x64sc"
if make -s -C "$B/src" x64sc >$T/link.log 2>&1; then
    cp "$B/src/x64sc" "$OUT"
    R=0
else
    cat $T/link.log
    R=1
fi
cp $T/libc64cart.a "$A"
[ -f $T/x64sc ] && cp $T/x64sc "$B/src/x64sc"
rm -rf $T
[ $R = 0 ] && echo "$OUT"
exit $R
