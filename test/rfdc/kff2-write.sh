#!/bin/sh
# Write job from the KFF2 menu in VICE with the KFF2 firmware (HLE): SHIFT+RETURN
# on TEST.G64 (or .D64), "Write to disk (RFDC)" (KFFU table of rfdc.prg).
#
#   VICEBUILD=~/build-aio VICESRC=~/vice-lre-simlink/vice [IMG=<file.d64|.g64>] \
#   [RFDC_BUILD=<folder>] [WORK=<folder>] ./kff2-write.sh <r|a>
#
# SD card: /utilities/rfdc.prg, rfdc-format.prg, g64conv.r.arm (empty, host
# build in the HLE), /TEST.G64 (source from common.sh, ID Q9, or IMG). Drive 8:
# formatted with ID ZZ (other data). Keys at fixed points (see test/README.md):
#   launcher (menuLoop)      down, SHIFT+RETURN; then down (and with a D64 down
#                            again at the next stop), RETURN on "Write to disk"
#   RFDC prompt (au3)        r = RETURN (write: format and verify) or a (abort)
#   end (fwa)                space -> R-M; screenshot menu.png in the launcher
# Check: r: target = source (all 683 sectors); a: target unchanged; back in
# the KFF2 menu.
set -e
T=$(cd "$(dirname "$0")" && pwd)
R=$(cd "$T/../.." && pwd)
B=${VICEBUILD:?}; S=${VICESRC:?}
W=${WORK:-$(mktemp -d)}
F=${1:?r or a}
case $F in r|a) ;; *) echo "case r or a"; exit 1 ;; esac
C=$B/src/c1541
mkdir -p "$W"; cd "$W"
rm -f menu.png e.png mon.log reu.bin
. "$T/common.sh"
rfdc_build
AU3=$(adr au3 copy.lab); FWA=$(adr fwa copy.lab)
make_disks
EXT=G64
if [ -n "${IMG:-}" ]; then
    case "$IMG" in
    *.g64|*.G64) cp "$IMG" source.g64
        "$C" -format "x,xx" d64 source.d64 > /dev/null 2>&1
        sed 's/^attach target.g64 8$/attach source.g64 8/; s/attach target.d64 9/attach source.d64 9/' cmds |
            "$C" > /dev/null 2>&1 || true ;;
    *) EXT=D64; cp "$IMG" img.d64
        python3 -I -c "open('source.d64', 'wb').write(open('img.d64', 'rb').read()[:174848])" ;;
    esac
fi
cp other.g64 target.g64; cp other.g64 target0.g64
"$R/firmware/hle/vice-link.sh" "$W/x64sc-kff2" > /dev/null
A=$(launcher_anchor)
kff2_cfg
rm -f sd.img; truncate -s 128M sd.img
mkfs.fat -F 32 -n KFF2 sd.img > /dev/null
mmd -i sd.img ::utilities
: > empty
mcopy -i sd.img "$O/rfdc.prg" ::utilities/rfdc.prg
mcopy -i sd.img "$O/rfdc-format.prg" ::utilities/rfdc-format.prg
mcopy -i sd.img empty ::utilities/g64conv.r.arm
if [ "$EXT" = D64 ]; then mcopy -i sd.img img.d64 ::TEST.D64; else mcopy -i sd.img source.g64 ::TEST.G64; fi
mcopy -i sd.img cfg.bin ::.KFF2.cfg
# File options of a D64: "Open", "Mount", ... - two more lines down than for a G64
if [ "$EXT" = D64 ]; then K2="\\\\x11"; K2E="enable 6; "; else K2="\\\\x11\\\\x0d"; K2E=""; fi
if [ "$F" = a ]; then CMD3="disable 3; enable 5; keybuf a"; else CMD3="disable 3; keybuf \\\\x0d"; fi
cat > mon.txt <<MON
trace exec \$$A
command 1 "disable 1; keybuf \\\\x11\\\\x8d"
trace exec \$$A
ignore 2 1
command 2 "disable 2; ${K2E}keybuf $K2"
trace exec \$$AU3
command 3 "$CMD3"
trace exec \$$FWA
command 4 "disable 4; enable 5; screenshot \"$W/done.png\" 2; keybuf \\\\x20"
trace exec \$$A
disable 5
command 5 "disable 5; screenshot \"$W/menu.png\" 2; quit"
MON
# D64: the further cursor keys only at the next stop (two keys at once get lost)
cat >> mon.txt <<MON
trace exec \$$A
disable 6
command 6 "disable 6; keybuf \\\\x11\\\\x11\\\\x0d"
MON
./x64sc-kff2 -default -directory "$S/data" -sounddev dummy -warp -seed 1 \
    -drive8wobblefrequency 0 -drive8wobbleamplitude 0 -drive8truedrive \
    -reu -reusize 1024 -reuimage "$W/reu.bin" -reuimagerw -8 target.g64 -cartkff2 sd.img \
    -moncommands mon.txt -monlog -monlogname mon.log \
    -limitcycles 700000000 -exitscreenshot e.png > x.log 2>&1 || true
ok=1
if [ "$F" = a ]; then
    if cmp -s target.g64 target0.g64; then echo "Target unchanged (correct)"
    else echo "ERROR: target changed"; ok=0; fi
else
    target_d64
    N=$(sectors_different target.d64)
    echo "Target: $N of 683 sectors different"
    [ "$N" = 0 ] || ok=0
fi
if [ -f menu.png ]; then
    echo "Back in the KFF2 menu (menu.png: folder / with TEST.$EXT)"
else
    echo "ERROR: KFF2 menu not reached (see e.png)"; ok=0
fi
if [ $ok = 1 ]; then
    echo "Write job $F OK (files in $W)"
else
    echo "ERROR (files in $W)"; exit 1
fi
