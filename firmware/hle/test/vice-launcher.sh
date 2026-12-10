#!/bin/sh
# Test of the utility menu and the device numbers in VICE (headless).
#
#   VICEBUILD=~/build-kff2 VICESRC=~/vice-lre-simlink/vice ./vice-launcher.sh
#
# Empty SD card with UT.PRG. The keys are fed by the monitor at a fixed point
# (first call of showDir in the launcher, see testregeln/vice-testlaeufe.md):
#   Shift+Return  file options of UT.PRG
#   Down, Down    "Add to utilities"
#   Return        add, back to the directory
#   F3            utility menu
#   Return        start UT (bus test, drive emulation, LOAD and RUN)
# UT prints the device of the LOAD and the R-I line of device 12 and of it.
# Cases: VICE drive 8 on (additional device 9 expected), drive 8 off
# (additional device 8 expected). Checks: config entry and device numbers,
# runs with the same settings give the same screen.
# Status 10.12.: Checkpoint on showDir does not fire in VICE (single address
# in the launcher ROM), see docufolder vice/anfrage-kff2-checkpoint.md.
# Needs: mkfs.fat, mtools, python3, petcat (from the VICE build).
set -e
B=${VICEBUILD:?}; S=${VICESRC:?}
H=$(cd "$(dirname "$0")" && pwd)
L=$H/../../../launcher/build/KungFuLauncher_v2.XX.bin.lbl
T=$(mktemp -d)
"$H/vice-link.sh" "$T/x64sc-kff2" >/dev/null
SHOWDIR=$(awk '$3 == "._showDir" { print substr($2, 3) }' "$L")
cd $T
cat > ut.bas <<'BAS'
10 e=peek(186):print"fa";e
20 d=12:gosub100:d=e:gosub100
30 end
100 open15,d,15,"r-i"
110 get#15,a$:print a$;:if st=0 then 110
120 close15:return
BAS
"$B/src/tools/petcat/petcat" -w2 -o ut.prg -- ut.bas
cat > mon.txt <<MON
trace exec \$$SHOWDIR
command 1 "disable 1; keybuf \\x8d\\x11\\x11\\x0d\\x86\\x0d"
MON
run() {    # run <number> <options>
    N=$1
    rm -f sd$N.img
    truncate -s 128M sd$N.img
    mkfs.fat -F 32 -n KFF2 sd$N.img >/dev/null
    mcopy -i sd$N.img ut.prg ::UT.PRG
    shift
    ./x64sc-kff2 -default -directory "$S/data" -sounddev dummy -warp -seed 1 \
        "$@" -moncommands mon.txt -cartkff2 sd$N.img \
        -limitcycles 30000000 -exitscreenshot s$N.png > x$N.log 2>&1 || true
    mcopy -i sd$N.img ::.KFF2.cfg cfg$N.bin
}
NOWOB="-drive8wobblefrequency 0 -drive8wobbleamplitude 0"
for N in 1 2; do run $N $NOWOB; done                 # drive 8 on
for N in 3 4; do run $N $NOWOB -drive8type 0; done   # drive 8 off
for N in 5 6; do run $N; done                        # drive 8 on, wobble
ok=1
check() {  # check <number> <additional device>
    python3 -I - "cfg$1.bin" "$2" <<'PY' || ok=0
import sys
c = open(sys.argv[1], "rb").read()
extra = int(sys.argv[2])
util = c[1044:1044+17+256]
name = util[:17].split(b"\0")[0]
path = util[17:].split(b"\0")[0]
res = len(c) == 1044 + 10*273 and c[6] == 0 and c[7] == extra \
      and name == b"UT" and path == b"/UT.PRG"
print("cfg %s: Laenge %d, Grundadresse %d (0 = 12), Zusatz %d, %s=%s -> %s" %
      (sys.argv[1], len(c), c[6], c[7], name.decode(), path.decode(),
       "OK" if res else "FEHLER"))
sys.exit(0 if res else 1)
PY
}
check 1 9; check 3 8; check 5 9
cmp -s s1.png s2.png || ok=0
cmp -s s3.png s4.png || ok=0
cmp -s s5.png s6.png || ok=0
if [ $ok = 1 ]; then
    echo "Launcher OK (Bildschirm: $T/s1.png, $T/s3.png, $T/s5.png)"
else
    echo "FEHLER (Dateien in $T)"; exit 1
fi
