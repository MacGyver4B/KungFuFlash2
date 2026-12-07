#!/bin/sh
# Test of the REU commands in VICE with the firmware library (headless).
#
#   VICEBUILD=~/build-kff2 VICESRC=~/vice-lre-simlink/vice ./vice-reu.sh
#
# Links x64sc-kff2 (vice-link.sh), puts reu-commands.bas and a synthetic G64
# on an SD image, starts the program from the launcher (RETURN) and checks:
# R-L/R-S round trip gives an identical G64 file, two runs give the same
# screen. Needs: mkfs.fat, mtools, python3, petcat (from the VICE build).
set -e
B=${VICEBUILD:?}; S=${VICESRC:?}
H=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d)
"$H/vice-link.sh" "$T/x64sc-kff2" >/dev/null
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
PY
"$B/src/tools/petcat/petcat" -w2 -o rl.prg -- "$H/reu-commands.bas"
for i in 1 2; do
    rm -f sd$i.img
    truncate -s 128M sd$i.img
    mkfs.fat -F 32 -n KFF2 sd$i.img >/dev/null
    mcopy -i sd$i.img rl.prg ::RL.PRG
    mcopy -i sd$i.img t.g64 ::T.G64
    ./x64sc-kff2 -default -directory "$S/data" -sounddev dummy -warp -seed 1 \
        +autostart-delay-random -cartkff2 sd$i.img -keybuf '\x0d' \
        -limitcycles 12000000 -exitscreenshot s$i.png > x$i.log 2>&1 || true
done
mcopy -o -i sd1.img ::OUT.G64 out.g64
if cmp -s t.g64 out.g64 && cmp -s s1.png s2.png; then
    echo "REU-Befehle OK (Bildschirm: $T/s1.png)"
else
    echo "FEHLER (Dateien in $T)"; exit 1
fi
