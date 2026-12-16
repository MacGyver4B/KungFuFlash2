#!/bin/sh
# Test of the utility menu and the device numbers in VICE (headless).
#
#   VICEBUILD=~/build-aio VICESRC=~/vice-lre-simlink/vice ./vice-launcher.sh
#
# Empty SD card with /utilities/ut.prg (KFFU table, entry "UT"). The keys are fed by the monitor at a fixed point
# (see test/README.md): in menuLoop right after waitRelease()
# that follows each new screen, one key group per screen (waitRelease empties the
# keyboard buffer). Checkpoint n ignores the first n-1 hits, then feeds its key
# and disables itself. Backslashes are doubled, the monitor reads them once.
#   F3            utility menu (entry "UT" from the KFFU table)
#   Return        start UT (bus test, drive emulation, LOAD and RUN)
# UT prints the device of the LOAD and the R-I line of device 12 and of it.
# Cases: VICE drive 8 on (additional device 9 expected), drive 8 off
# (additional device 8 expected). Checks: device numbers in the config,
# runs with the same settings give the same screen.
# Needs: mkfs.fat, mtools, python3, petcat (from the VICE build).
set -e
B=${VICEBUILD:?}; S=${VICESRC:?}
H=$(cd "$(dirname "$0")" && pwd)
LB=$H/../../launcher/build/KungFuLauncher_v2.XX
T=$(mktemp -d)
"$H/../../firmware/hle/vice-link.sh" "$T/x64sc-kff2" >/dev/null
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
cat > ut.bas <<'BAS'
10 e=peek(186):print"fa";e
20 d=12:gosub100:d=e:gosub100
30 end
100 open15,d,15,"r-i"
110 get#15,a$:print a$;:if st=0 then 110
120 close15:return
BAS
"$B/src/tools/petcat/petcat" -w2 -l 0901 -o utb.prg -- ut.bas
# ut.prg: 10 SYS2061, at $080D JMP + KFFU table ("UT"), code that starts the
# BASIC part at $0901 (TXTTAB, CLR, RUN loop)
python3 -I - <<'PY'
b = open("utb.prg", "rb").read()[2:]
code = bytes([0xa9, 0x01, 0x85, 0x2b, 0xa9, 0x09, 0x85, 0x2c,
              0x20, 0x59, 0xa6, 0x4c, 0xae, 0xa7])
tab = b"KFFU\x01\x01" + b"UR" + bytes(6) + b"UT\0"
head = bytes([0x0b, 0x08, 0x0a, 0x00, 0x9e]) + b"2061" + bytes(3)
start = 0x080d + 3 + len(tab)
m = head + bytes([0x4c, start & 0xff, start >> 8]) + tab + code
assert 0x0801 + len(m) <= 0x0900
m = m.ljust(0x0900 - 0x0801, b"\0") + b"\0" + b
open("ut.prg", "wb").write(bytes([0x01, 0x08]) + m)
PY
# Per screen: F3 | Return (start)
: > mon.txt
n=0
for k in 'x86' 'x0d'; do
    n=$((n+1))
    keys=$(printf '%s' "$k" | sed 's/ *x/\\\\x/g')
    printf 'trace exec $%s\n' "$ANCHOR" >> mon.txt
    [ $n -gt 1 ] && printf 'ignore %d %d\n' $n $((n-1)) >> mon.txt
    printf 'command %d "disable %d; keybuf %s"\n' $n $n "$keys" >> mon.txt
done
run() {    # run <number> <options>
    N=$1
    rm -f sd$N.img
    truncate -s 128M sd$N.img
    mkfs.fat -F 32 -n KFF2 sd$N.img >/dev/null
    mmd -i sd$N.img ::utilities; mcopy -i sd$N.img ut.prg ::utilities/ut.prg
    shift
    ./x64sc-kff2 -default -directory "$S/data" -sounddev dummy -warp -seed 1 \
        "$@" -moncommands mon.txt -monlog -monlogname mon$N.log -cartkff2 sd$N.img \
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
res = len(c) == 1044 and c[8] == 0 and c[9] == extra
print("cfg %s: length %d, base %d (0 = 12), additional %d -> %s" %
      (sys.argv[1], len(c), c[8], c[9], "OK" if res else "ERROR"))
sys.exit(0 if res else 1)
PY
}
check 1 9; check 3 8; check 5 9
cmp -s s1.png s2.png || ok=0
cmp -s s3.png s4.png || ok=0
cmp -s s5.png s6.png || ok=0
if [ $ok = 1 ]; then
    echo "Launcher OK (screens: $T/s1.png, $T/s3.png, $T/s5.png)"
else
    echo "ERROR (files in $T)"; exit 1
fi
