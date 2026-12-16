#!/bin/sh
# Link an x64sc with the KFF2 firmware library instead of the dummy of VICE.
#
#   VICEBUILD=~/build-aio ./vice-link.sh [output]
#
# VICEBUILD is a built VICE tree of the VICE fork (with the kff2 cartridge).
# The archive libc64cart.a and x64sc are changed only for the link and
# restored afterwards, also on an error; the result goes to <output>
# (default: $VICEBUILD/src/x64sc-kff2). version=... is passed to make.
set -e
B=${VICEBUILD:?}
H=$(cd "$(dirname "$0")" && pwd)
OUT=${1:-$B/src/x64sc-kff2}
A=$B/src/c64/cart/libc64cart.a
T=$(mktemp -d)
make -s -C "$H" ${version:+version=$version} >/dev/null
mkdir -p "$(dirname "$OUT")"
cp "$A" $T/libc64cart.a
[ -f "$B/src/x64sc" ] && cp -p "$B/src/x64sc" $T/x64sc
restore() {
    cp -p $T/libc64cart.a "$A"
    [ -f $T/x64sc ] && cp -p $T/x64sc "$B/src/x64sc"
    rm -rf $T
}
trap restore EXIT
(cd $T && ar x "$H/build/libkff2hle.a")
ar d "$A" kff2hle-dummy.o
ar r "$A" $T/firmware_hle.o $T/kff2hle_lib.o $T/launcher_bin.o $T/util_*.o
rm -f "$B/src/x64sc"
if ! make -s -C "$B/src" x64sc >$T/link.log 2>&1; then
    cat $T/link.log
    exit 1
fi
cp "$B/src/x64sc" "$OUT"
echo "$OUT"
