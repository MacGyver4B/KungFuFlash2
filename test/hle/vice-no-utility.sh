#!/bin/sh
# REU commands without the utility g64conv.r.arm in /utilities: commands that
# need it answer 31,SYNTAX ERROR like the 1541, the others work.
#
#   VICEBUILD=~/build-aio VICESRC=~/vice-lre-simlink/vice ./vice-no-utility.sh
#
# SD card without /utilities, with T.D64 (copy of test/reu/t.d64) and NU.PRG,
# started by the KFF2 by itself (like vice-reu.sh). NU.PRG writes the status of
#   R-L:T.D64   (D64 -> G64 needs g64conv)          expected 31
#   R-G         (RFDC capture -> G64 needs g64conv) expected 31
#   R-Z         (unknown command)                   expected 31
#   R-L:T.REU   (REU image, no utility needed)      expected 00
# to the file NU.TXT on the SD card (written at the end).
# Needs: mkfs.fat, mtools, python3, petcat (from the VICE build).
set -e
B=${VICEBUILD:?}; S=${VICESRC:?}
H=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d)
"$H/../../firmware/hle/vice-link.sh" "$T/x64sc-kff2" >/dev/null
cd $T
python3 -I - <<'PY'
import struct
# .KFF2.cfg: boot NU.PRG from the SD card (CFG_DISK, autostart PRG)
cfg = b"KFF2\x01" + bytes([0]) + struct.pack("<HI", 0x0008, 0) + bytes([4])
cfg += bytes(6) + bytes(1 + 256 + 128)
cfg += b"/".ljust(512, b"\0") + b"NU.PRG".ljust(128, b"\0")
assert len(cfg) == 1044
open("kff2.cfg", "wb").write(cfg)
open("t.reu", "wb").write(bytes(1024 * 1024))
PY
cat > nu.bas <<'BAS'
5 d=peek(186)
10 c$="r-l:t.d64":gosub100:c$="r-g":gosub100
20 c$="r-z":gosub100:c$="r-l:t.reu":gosub100
30 open2,d,2,"nu.txt,s,w":print#2,r$;:close2:end
100 open15,d,15,c$:input#15,a$,b$:close15
110 print c$;" ";a$;",";b$:r$=r$+c$+" "+a$+chr$(13):return
BAS
"$B/src/tools/petcat/petcat" -w2 -o nu.prg -- nu.bas
run() {    # run <number>
    N=$1
    rm -f sd$N.img
    truncate -s 128M sd$N.img
    mkfs.fat -F 32 -n KFF2 sd$N.img >/dev/null
    mcopy -i sd$N.img nu.prg ::NU.PRG
    mcopy -i sd$N.img "$H/../reu/t.d64" ::T.D64
    mcopy -i sd$N.img t.reu ::T.REU
    mcopy -i sd$N.img kff2.cfg ::.KFF2.cfg
    ./x64sc-kff2 -default -directory "$S/data" -sounddev dummy -warp -seed 1 \
        -drive8wobblefrequency 0 -drive8wobbleamplitude 0 +autostart-delay-random \
        -cartkff2 sd$N.img -limitcycles 30000000 -exitscreenshot s$N.png \
        > x$N.log 2>&1 || true
}
run 1; run 2
ok=1
cmp -s s1.png s2.png || { echo "ERROR: runs differ"; ok=0; }
mtype -i sd1.img ::NU.TXT | tr '\r' '\n' > nu.txt || true
cat nu.txt
printf 'R-L:T.D64 31\nR-G 31\nR-Z 31\nR-L:T.REU 00\n' > want.txt
cmp -s nu.txt want.txt || { echo "ERROR: expected"; cat want.txt; ok=0; }
if [ $ok = 1 ]; then
    echo "Without utility OK (screen: $T/s1.png)"
else
    echo "ERROR (files in $T)"; exit 1
fi
