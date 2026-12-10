#!/bin/sh
# Does the REU content survive a change of tool via the launcher?
#
#   VICEBUILD=~/build-kff2 VICESRC=~/vice-lre-simlink/vice ./vice-reu-keep.sh
#
# SD card with RA.PRG and RB.PRG, both entered as utilities in .KFF2.cfg.
#   RA  writes a pattern by DMA into the REU (banks 0, 5, 10, 15, 256 bytes
#       each at $x1234), then waits in a loop at $C200.
#   C64 reset at the loop (monitor, fixed point) -> back to the launcher.
#   RB  reads the four blocks back and prints the number of wrong bytes.
# Keys per launcher screen (see vice-launcher.sh): F3 | Return (RA) |
# after the reset the firmware asks how to save the changed REU ("Unsaved
# changes"): Down Down Return (Cancel) | F3 | Down Return (RB).
# Case 1: REU autoload off. Case 2: autoload on with AUTO.REU ($EE); RA
# makes the REU dirty, so the firmware must not load AUTO.REU again.
#
# Result 11.12.: case 1 "falsche bytes 0" (kept), case 2 "falsche bytes
# 1020": Cancel in the dialog clears the dirty flag, the restart then loads
# AUTO.REU again.
# Note: in the HLE the REU is the one of VICE. On real hardware it is a
# buffer of the firmware (crt_buf); whether other functions of the menu
# overwrite it, this test cannot show.
# Needs: mkfs.fat, mtools, python3, petcat (from the VICE build).
set -e
B=${VICEBUILD:?}; S=${VICESRC:?}
H=$(cd "$(dirname "$0")" && pwd)
LB=$H/../../../launcher/build/KungFuLauncher_v2.XX
T=$(mktemp -d)
"$H/vice-link.sh" "$T/x64sc-kff2" >/dev/null
# Address after "jsr _waitRelease" in _menuLoop
ANCHOR=$(python3 -I - "$LB" <<'PY'
import sys
lbl = {}
for line in open(sys.argv[1] + ".bin.lbl"):
    f = line.split()
    lbl[f[2]] = int(f[1], 16)
b = open(sys.argv[1] + ".bin", "rb").read()
w, i = lbl["._waitRelease"], lbl["._menuLoop"] - 0x8000
jsr = bytes([0x20, w & 0xff, w >> 8])
print("%04x" % (0x8000 + b.index(jsr, i) + 3))
PY
)
cd $T
cat > ra.bas <<'BAS'
10 for i=0 to 255:poke 49152+i,(i*7+3)and255:next
20 for b=0 to 15 step 5
30 poke 57090,0:poke 57091,192
40 poke 57092,52:poke 57093,18:poke 57094,b
50 poke 57095,0:poke 57096,1:poke 57098,0
60 poke 57089,144:next
70 print"reu gefuellt"
80 poke 49664,76:poke 49665,0:poke 49666,194:sys 49664
BAS
cat > rb.bas <<'BAS'
10 e=0:for b=0 to 15 step 5
20 poke 57090,0:poke 57091,193
30 poke 57092,52:poke 57093,18:poke 57094,b
40 poke 57095,0:poke 57096,1:poke 57098,0:poke 57089,145
50 for i=0 to 255:if peek(49408+i)<>((i*7+3)and255) then e=e+1
60 next:next
70 print"falsche bytes";e
BAS
"$B/src/tools/petcat/petcat" -w2 -o ra.prg -- ra.bas
"$B/src/tools/petcat/petcat" -w2 -o rb.prg -- rb.bas
python3 -I - <<'PY'
# .KFF2.cfg (CFG_FILE, file_types.h) with the utilities RA and RB;
# boot type CFG_NONE: the launcher menu
def cfg(flags, reufile):
    c = b"KFF2\x01" + bytes([0]) + (flags).to_bytes(2, "little")
    c += bytes([0, 0]) + bytes(2) + bytes([0])      # devices, reserved, boot
    c += bytes(6)                                   # crt/img union
    c += bytes([0]) + b"/".ljust(256, b"\0") + reufile.ljust(128, b"\0")
    c += b"/".ljust(512, b"\0") + bytes(128)
    assert len(c) == 1044
    for name, path in ((b"RA", b"/RA.PRG"), (b"RB", b"/RB.PRG")):
        c += name.ljust(17, b"\0") + path.ljust(256, b"\0")
    c += bytes(273 * 8)
    assert len(c) == 3774
    return c
open("cfg1.bin", "wb").write(cfg(0x0000, b""))
open("cfg2.bin", "wb").write(cfg(0x0004, b"AUTO.REU"))
open("auto.reu", "wb").write(b"\xee" * 1024 * 1024)
PY
: > mon.txt
n=0
for k in 'x86' 'x0d' 'x11 x11 x0d' 'x86' 'x11 x0d'; do
    n=$((n+1))
    keys=$(printf '%s' "$k" | sed 's/ *x/\\\\x/g')
    printf 'trace exec $%s\n' "$ANCHOR" >> mon.txt
    [ $n -gt 1 ] && printf 'ignore %d %d\n' $n $((n-1)) >> mon.txt
    printf 'command %d "disable %d; keybuf %s"\n' $n $n "$keys" >> mon.txt
done
n=$((n+1))
printf 'trace exec $c200\ncommand %d "disable %d; reset 0"\n' $n $n >> mon.txt
run() {    # run <number> <cfg> <options>
    N=$1; C=$2
    rm -f sd$N.img
    truncate -s 128M sd$N.img
    mkfs.fat -F 32 -n KFF2 sd$N.img >/dev/null
    mcopy -i sd$N.img ra.prg ::RA.PRG
    mcopy -i sd$N.img rb.prg ::RB.PRG
    mcopy -i sd$N.img $C ::.KFF2.cfg
    [ $C = cfg2.bin ] && mcopy -i sd$N.img auto.reu ::AUTO.REU
    shift 2
    ./x64sc-kff2 -default -directory "$S/data" -sounddev dummy -warp -seed 1 \
        "$@" -moncommands mon.txt -monlog -monlogname mon$N.log \
        -cartkff2 sd$N.img -limitcycles 60000000 -exitscreenshot s$N.png \
        > x$N.log 2>&1 || true
}
NOWOB="-drive8wobblefrequency 0 -drive8wobbleamplitude 0"
run 1 cfg1.bin $NOWOB; run 2 cfg1.bin $NOWOB
run 3 cfg2.bin $NOWOB; run 4 cfg2.bin $NOWOB
ok=1
cmp -s s1.png s2.png || ok=0
cmp -s s3.png s4.png || ok=0
if [ $ok = 1 ]; then
    echo "Laeufe gleich - Ergebnis im Bild: $T/s1.png (ohne Autoload), $T/s3.png (mit)"
else
    echo "FEHLER: Laeufe ungleich (Dateien in $T)"; exit 1
fi
