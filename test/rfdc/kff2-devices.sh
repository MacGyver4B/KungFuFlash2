#!/bin/sh
# Finding the KFF2 and the 1541 (rfdc/c64/devices.inc) with the KFF2 firmware
# (HLE) in VICE: rfdc-format.prg from the KFF2 utility menu.
#
#   VICEBUILD=~/build-aio VICESRC=~/vice-lre-simlink/vice [RFDC_BUILD=<folder>] \
#   [WORK=<folder>] ./kff2-devices.sh
#
# /utilities/rfdc-format.prg (KFFU table, entry "RFDC format") is started with
# F3, RETURN; name and ID with RETURN (defaults). The KFF2 puts its additional
# device on the first free one of 8-11, RFDC looks for the KFF2 and the 1541.
# Keys at fixed points (see test/README.md); the screen is read at the end
# (label schluss) from the screen memory. Cases (two runs each, same screen):
#   1  1541 on 8          -> "1541 ON DEVICE 8, KFF2 ON 9", format runs
#   2  1541 on 9, 8 off   -> "1541 ON DEVICE 9, KFF2 ON 8"
#   3  no 1541            -> "NO 1541 ON DEVICE 8-11"
set -e
T=$(cd "$(dirname "$0")" && pwd)
R=$(cd "$T/../.." && pwd)
B=${VICEBUILD:?}; S=${VICESRC:?}
W=${WORK:-$(mktemp -d)}
mkdir -p "$W"; cd "$W"
. "$T/common.sh"
rfdc_build
(cd "$O" && xa -DWERKZEUG=1 -l "$W/fmt.lab" -o "$W/xa3.bin" format.a65 > /dev/null 2>&1)
INP=$(adr ei1 fmt.lab); ID=$(adr st3 fmt.lab); END=$(adr schluss fmt.lab)
"$R/firmware/hle/vice-link.sh" "$W/x64sc-kff2" > /dev/null
A=$(launcher_anchor)
kff2_cfg
# F3, RETURN in the launcher; RETURN at the name input (ei1 waits for a key),
# after it (st3) RETURN at the ID input. The RFDC checkpoints are armed only
# after the start (the program runs from $0801 like parts of the launcher).
# End: screen memory to the log, quit.
cat > mon.txt <<MON
trace exec \$$A
command 1 "disable 1; keybuf \\\\x86"
trace exec \$$A
ignore 2 1
command 2 "disable 2; enable 3; enable 4; enable 6; keybuf \\\\x0d"
trace exec \$$INP
disable 3
command 3 "disable 3; keybuf \\\\x0d"
trace exec \$$ID
disable 4
command 4 "disable 4; enable 5"
trace exec \$$INP
disable 5
command 5 "disable 5; keybuf \\\\x0d"
trace exec \$$END
disable 6
command 6 "disable 6; m 0400 07e7; quit"
MON
"$B/src/c1541" -format "rfdc,rf" g64 empty.g64 > /dev/null
run() {    # run <number> <options>
    N=$1; shift
    rm -f sd$N.img; cp empty.g64 d$N.g64
    truncate -s 128M sd$N.img
    mkfs.fat -F 32 -n KFF2 sd$N.img > /dev/null
    mmd -i sd$N.img ::utilities
    mcopy -i sd$N.img "$O/rfdc-format.prg" ::utilities/rfdc-format.prg
    mcopy -i sd$N.img cfg.bin ::.KFF2.cfg
    ./x64sc-kff2 -default -directory "$S/data" -sounddev dummy -warp -seed 1 \
        -drive8wobblefrequency 0 -drive8wobbleamplitude 0 \
        -drive9wobblefrequency 0 -drive9wobbleamplitude 0 "$@" \
        -moncommands mon.txt -monlog -monlogname mon$N.log -cartkff2 sd$N.img \
        -limitcycles 200000000 -exitscreenshot s$N.png > x$N.log 2>&1 || true
}
for N in 1 2; do run $N -8 d$N.g64; done
for N in 3 4; do run $N -drive8type 0 -drive9type 1541 -9 d$N.g64; done
for N in 5 6; do run $N -drive8type 0; done
ok=1
for p in "1 2" "3 4" "5 6"; do set -- $p; cmp -s s$1.png s$2.png || { echo "ERROR: runs $1/$2 differ"; ok=0; }; done
python3 -I - <<'PY' || ok=0
import re, sys
def screen(log):
    text = ""
    for line in open(log, errors="replace"):
        m = re.match(r">C:([0-9a-f]{4})((?:  ?[0-9a-f]{2})+)", line)
        if m:
            for x in m.group(2).split():
                c = int(x, 16) & 0x7f
                text += chr(64 + c) if 1 <= c <= 26 else chr(c) if 32 <= c <= 63 else " "
    return text
ok = True
for n, want in ((1, "1541 ON DEVICE 8, KFF2 ON 9"), (3, "1541 ON DEVICE 9, KFF2 ON 8"),
                (5, "NO 1541 ON DEVICE 8-11")):
    res = want in screen("mon%d.log" % n)
    print("case %d: %-30s %s" % ((n + 1) // 2, want, "ok" if res else "ERROR"))
    ok &= res
sys.exit(0 if ok else 1)
PY
if [ $ok = 1 ]; then
    echo "Devices OK (screens: $W/s1.png $W/s3.png $W/s5.png)"
else
    echo "ERROR (files in $W)"; exit 1
fi
