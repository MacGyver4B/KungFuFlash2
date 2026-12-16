#!/bin/sh
# Test of the REU commands in VICE with the firmware library (headless).
#
#   VICEBUILD=~/build-aio VICESRC=~/vice-lre-simlink/vice ./vice-reu.sh
#
# Links x64sc-kff2 (vice-link.sh), puts reu-commands.bas, a synthetic G64 and
# a .KFF2.cfg on an SD image. The config lets the KFF2 start the program by
# itself after power-on, like RETURN in the launcher (no keyboard input during
# the run, see test/README.md). Runs without and with drive
# wobble, two of each; checks: R-L aligns a G64 (write-ready for RFDC, since
# 13.12.), so T.G64 -> OUT.G64 may change; an aligned G64 must survive the
# round trip unchanged (OUT.G64 -> OUT2.G64), runs with the same settings give
# the same screen.
# Needs: mkfs.fat, mtools, python3, petcat (from the VICE build).
set -e
B=${VICEBUILD:?}; S=${VICESRC:?}
H=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d)
"$H/../../firmware/hle/vice-link.sh" "$T/x64sc-kff2" >/dev/null
cd $T
python3 -I - <<'PY'
import struct
tracks, maxs = 84, 7928
offs, speeds, data = [0]*tracks, [0]*tracks, b""
pos = 12 + tracks*8
for t in (0, 2, 34):
    tr = bytes([(t+i) & 0xff for i in range(7692)])
    offs[t], speeds[t] = pos, 3
    data += struct.pack("<H", len(tr)) + tr
    pos += 2 + len(tr)
g = b"GCR-1541" + bytes([0, tracks]) + struct.pack("<H", maxs)
g += b"".join(struct.pack("<I", o) for o in offs)
g += b"".join(struct.pack("<I", s) for s in speeds) + data
open("t.g64", "wb").write(g)

# .KFF2.cfg (CFG_FILE, file_types.h): boot RL.PRG from the SD card like RETURN
# in the launcher (CFG_DISK = 4, DISK_MODE_FS), setting "Autostart PRG" on
# (CFG_FLAG_AUTOSTART_PRG = 0x0008)
cfg = b"KFF2\x01" + bytes([0]) + struct.pack("<HI", 0x0008, 0) + bytes([4])
cfg += bytes(6)                         # img: mode FS, element (union of 6)
cfg += bytes(1 + 256 + 128)             # reu: type, path, file
cfg += b"/".ljust(512, b"\0") + b"RL.PRG".ljust(128, b"\0")
assert len(cfg) == 1044
open("kff2.cfg", "wb").write(cfg)
PY
"$B/src/tools/petcat/petcat" -w2 -o rl.prg -- "$H/reu-commands.bas"
run() {    # run <number> <wobble options>
    N=$1
    rm -f sd$N.img
    truncate -s 128M sd$N.img
    mkfs.fat -F 32 -n KFF2 sd$N.img >/dev/null
    mcopy -i sd$N.img rl.prg ::RL.PRG
    mcopy -i sd$N.img t.g64 ::T.G64
    mmd -i sd$N.img ::utilities; : > g64conv.r.arm
    mcopy -i sd$N.img g64conv.r.arm ::utilities/g64conv.r.arm  # see ../README.md
    mcopy -i sd$N.img kff2.cfg ::.KFF2.cfg
    shift
    ./x64sc-kff2 -default -directory "$S/data" -sounddev dummy -warp -seed 1 \
        +autostart-delay-random "$@" -cartkff2 sd$N.img \
        -limitcycles 12000000 -exitscreenshot s$N.png > x$N.log 2>&1 || true
}
NOWOB="-drive8wobblefrequency 0 -drive8wobbleamplitude 0"
for N in 1 2; do run $N $NOWOB; done      # without wobble
for N in 3 4; do run $N; done             # with wobble (-default)
ok=1
for N in 1 3; do
    mcopy -o -i sd$N.img ::OUT.G64 out$N.g64 || ok=0
    mcopy -o -i sd$N.img ::OUT2.G64 outb$N.g64 || ok=0
    cmp -s out$N.g64 outb$N.g64 || ok=0
done
cmp -s s1.png s2.png || ok=0
cmp -s s3.png s4.png || ok=0
if [ $ok = 1 ]; then
    echo "REU commands OK, without/with wobble (screens: $T/s1.png, $T/s3.png)"
else
    echo "ERROR (files in $T)"; exit 1
fi
