#!/bin/sh
# RFDC copy (rfdc.prg) in VICE: true drive emulation 1541 on 8, REU 1 MB.
#
#   VICEBUILD=~/build-aio VICESRC=~/vice-lre-simlink/vice [KFF2=1] \
#   [RFDC_BUILD=<folder>] [WORK=<folder>] ./copy-test.sh <case> [VICE options]
#
# Cases (target disk):
#   empty   unformatted disk (only $55) - formatted with the source ID
#   other   formatted with ID "ZZ" (random data) - quick format with the
#           source ID before writing
#   quick   like other, with key F (quick format before writing)
#   same    formatted with the source ID "Q9" (other data) - headers stay
#   image   key I (no reading): the REU from REUBIN or from a previous run
#           in the same WORK, target like other
# With KFF2=1 RFDC runs with the KFF2 firmware (HLE, firmware/hle): started
# from the launcher (F3, RETURN), R-G/R-A/R-N in the firmware. Only then:
#   save    like same, then S, ".D64" appended to the proposed name, RETURN:
#           /RFDC/RFDC_SOURCE.D64 on the SD card
#   early   like same, but S already at "INSERT THE TARGET DISK" (before
#           writing), RETURN on the proposed name, then target and copy
#   load    empty REU, key I, first XX.G64 (missing: message, new input),
#           then TEST.G64 (in /RFDC/, or IMG=<file.d64|.g64>) - target like
#           other
# Source: source.d64/.g64 from common.sh (SRC=<file.d64> [SRCID=<ID>] instead).
# Keys at fixed points (monitor checkpoints, see test/README.md):
#   start (pq9)            "V" (verify) + space, case quick also "F"
#   target disk (kz2)      attach the target, space
#   end (fw2, next copy?)  screenshot, quit
# Check: target (G64) -> D64 with c1541, all sectors compared with the
# source; with KFF2 also the G64 in the REU.
# Do not run two tests with KFF2=1 on the same VICEBUILD at the same time
# (vice-link.sh links x64sc there for a moment).
set -e
T=$(cd "$(dirname "$0")" && pwd)
R=$(cd "$T/../.." && pwd)
B=${VICEBUILD:?}; S=${VICESRC:?}
W=${WORK:-$(mktemp -d)}
F=${1:?case}; shift
C=$B/src/c1541
mkdir -p "$W"; cd "$W"
rm -f end.png end2.png      # old results (a hanging run would look finished)
. "$T/common.sh"
rfdc_build
PQ9=$(adr pq9 copy.lab); FW2=$(adr fw2 copy.lab)
KZ2=$(adr kz2 kfmt.lab); EI1=$(adr ei1 kfmt.lab); KL8B=$(adr kl8b kfmt.lab)
make_disks
case $F in
    empty) cp empty.g64 target.g64; K1='v\\x20' ;;
    other|save) cp other.g64 target.g64; K1='v\\x20' ;;
    quick) cp other.g64 target.g64; K1='vf\\x20' ;;
    same|early) cp same.g64 target.g64; K1='v\\x20' ;;
    load) cp other.g64 target.g64; K1='i'
        python3 -I -c "open('reu.bin', 'wb').write(bytes(1048576))" ;;
    image) cp other.g64 target.g64; K1='i'
        if [ -n "${REUBIN:-}" ]; then cp "$REUBIN" reu.bin
        elif [ ! -f reu.bin ]; then
            echo "image: run another case with the same WORK first (or set REUBIN)"; exit 1
        fi ;;
    *) echo "unknown case: $F"; exit 1 ;;
esac
case $F in save|early|load)
    [ "${KFF2:-}" = 1 ] || { echo "case $F needs KFF2=1"; exit 1; } ;;
esac
cat > mon.txt <<MON
trace exec \$$PQ9
command 1 "disable 1; keybuf $K1"
trace exec \$$KZ2
command 2 "disable 2; attach \"$W/target.g64\" 8; keybuf \\\\x20"
MON
if [ "$F" = save ]; then cat >> mon.txt <<MON
trace exec \$$FW2
command 3 "disable 3; keybuf s"
MON
else cat >> mon.txt <<MON
trace exec \$$FW2
command 3 "disable 3; screenshot \"$W/end.png\" 2; quit"
MON
fi
if [ "${KFF2:-}" = 1 ]; then
    "$R/firmware/hle/vice-link.sh" "$W/x64sc-kff2" > /dev/null
    ANCHOR=$(launcher_anchor)
    kff2_cfg
    case $F in
    save) cat >> mon.txt <<MON
trace exec \$$EI1
command 4 "disable 4; keybuf .d64\\\\x0d"
trace exec \$$FW2
ignore 5 1
command 5 "disable 5; screenshot \"$W/end.png\" 2; quit"
MON
    ;;
    load) cat >> mon.txt <<MON
trace exec \$$EI1
command 4 "disable 4; keybuf xx.g64\\\\x0d"
trace exec \$$PQ9
ignore 5 1
command 5 "disable 5"
MON
    ;;
    image|early) cat >> mon.txt <<MON
trace exec \$$EI1
command 4 "disable 4; keybuf \\\\x0d"
trace exec \$$PQ9
ignore 5 1
command 5 "disable 5"
MON
    ;;
    *) cat >> mon.txt <<MON
trace exec \$$EI1
command 4 "disable 4"
trace exec \$$PQ9
ignore 5 1
command 5 "disable 5"
MON
    ;;
    esac
    # The RFDC checkpoints can be on addresses the launcher also runs through
    # (RFDC from $0801, the format part in the $8000 area): armed only after
    # F3, RETURN in the launcher (checkpoint 7), the others by their
    # predecessor
    printf 'disable 4\ndisable 2\ndisable 1\ndisable 3\ndisable 5\n' >> mon.txt
    sed -i 's/command 1 "disable 1; /command 1 "disable 1; enable 2; /' mon.txt
    case $F in
    save) sed -i 's/command 3 "disable 3; keybuf s"/command 3 "disable 3; enable 4; keybuf s"/' mon.txt ;;
    load|image) sed -i 's/command 1 "disable 1; /command 1 "disable 1; enable 4; /' mon.txt ;;
    esac
    cat >> mon.txt <<MON
trace exec \$$ANCHOR
command 6 "disable 6; keybuf \\\\x86"
trace exec \$$ANCHOR
ignore 7 1
command 7 "disable 7; enable 1; enable 3; enable 5; keybuf \\\\x0d"
MON
    if [ "$F" = early ]; then    # S at the target stop, after saving the same stop again
        sed -i 's/command 2 "disable 2; attach [^;]*; keybuf [^"]*"/command 2 "disable 2; enable 4; keybuf s"/' mon.txt
        sed -i 's/command 4 "disable 4; keybuf/command 4 "disable 4; enable 8; keybuf/' mon.txt
        cat >> mon.txt <<MON
trace exec \$$KZ2
disable 8
command 8 "disable 8; attach \\"$W/target.g64\\" 8; keybuf \\\\x20"
MON
    fi
    LEXT=g64; case "${IMG:-}" in *.d64|*.D64) LEXT=d64 ;; esac
    if [ "$F" = load ]; then    # first a name that does not exist, then TEST.G64
        cat >> mon.txt <<MON
trace exec \$$KL8B
command 8 "disable 8; enable 9"
trace exec \$$EI1
disable 9
command 9 "disable 9; keybuf test.$LEXT\\\\x0d"
MON
    fi
    rm -f sd.img; truncate -s 128M sd.img
    mkfs.fat -F 32 -n KFF2 sd.img > /dev/null
    mmd -i sd.img ::utilities
    : > empty
    mcopy -i sd.img "$O/rfdc.prg" ::utilities/rfdc.prg
    mcopy -i sd.img empty ::utilities/g64conv.r.arm     # HLE: host build, see firmware/hle
    mcopy -i sd.img cfg.bin ::.KFF2.cfg
    if [ "$F" = load ]; then
        mmd -i sd.img ::RFDC
        if [ -n "${IMG:-}" ]; then mcopy -i sd.img "$IMG" ::RFDC/TEST.$LEXT
        else mcopy -i sd.img source.g64 ::RFDC/TEST.G64; fi
    fi
    ./x64sc-kff2 -default -directory "$S/data" -sounddev dummy -warp -seed 1 \
        -drive8wobblefrequency 0 -drive8wobbleamplitude 0 -drive8truedrive \
        -reu -reusize 1024 -reuimage "$W/reu.bin" -reuimagerw -8 source.g64 \
        -cartkff2 sd.img "$@" -moncommands mon.txt -monlog -monlogname mon.log \
        -limitcycles 700000000 -exitscreenshot end2.png > x.log 2>&1 || true
else
    "$B/src/x64sc" -default -directory "$S/data" -sounddev dummy -warp -seed 1 \
        -drive8wobblefrequency 0 -drive8wobbleamplitude 0 -drive8truedrive \
        -reu -reusize 1024 -reuimage "$W/reu.bin" -reuimagerw -8 source.g64 \
        -autostartprgmode 1 -autostart "$O/rfdc.prg" \
        "$@" -moncommands mon.txt -monlog -monlogname mon.log \
        -limitcycles 600000000 -exitscreenshot end2.png > x.log 2>&1 || true
fi
ok=1
target_d64
N=$(sectors_different target.d64)
echo "Target: $N of 683 sectors different"
[ "$N" = 0 ] || ok=0
# REU: RFDC info block, and with KFF2 the G64 at the start (R-G)
python3 -I - <<'PY'
import struct
r = open("reu.bin", "rb").read()
i = r[0x5ff00:0x5ff00 + 49]
if i[:4] == b"RFDC" and i[4] in (1, 2):
    print("REU info block: ID %s%s, %d tracks, %d used" %
          (chr(i[5]), chr(i[6]), i[7], sum(1 for x in i[9:49] if x)))
else:
    print("REU: no info block")
if r[:8] == b"GCR-1541":
    n = r[9]; end = 0x0c + n * 8
    for t in range(n):
        o = struct.unpack("<I", r[0x0c + t * 4:0x10 + t * 4])[0]
        if o:
            end = max(end, o + 2 + struct.unpack("<H", r[o:o + 2])[0])
    open("reu.g64", "wb").write(r[:end])
PY
if [ "${KFF2:-}" = 1 ]; then
    if [ -f reu.g64 ]; then
        target_d64 reu.g64
        N=$(sectors_different target.d64)
        echo "G64 in the REU: $N of 683 sectors different"
        [ "$N" = 0 ] || ok=0
    else
        echo "ERROR: no G64 in the REU"; ok=0
    fi
fi
if [ "$F" = save ] || [ "$F" = early ]; then
    rm -f sd.d64; mcopy -n -i sd.img ::RFDC/RFDC_SOURCE.D64 sd.d64 2>/dev/null || true
    if [ -f sd.d64 ]; then
        N=$(sectors_different sd.d64)
        echo "/RFDC/RFDC_SOURCE.D64: $N of 683 sectors different"
        [ "$N" = 0 ] || ok=0
    else
        echo "ERROR: /RFDC/RFDC_SOURCE.D64 missing"; ok=0
    fi
fi
# End reached? Otherwise the program hangs (e.g. in the verify); the sectors
# can be right anyway if writing had finished
if [ ! -f end.png ]; then
    echo "ERROR: end not reached - program hangs (see end2.png)"; ok=0
fi
if [ $ok = 1 ]; then
    echo "RFDC copy $F OK (files in $W)"
else
    echo "ERROR (files in $W)"; exit 1
fi
