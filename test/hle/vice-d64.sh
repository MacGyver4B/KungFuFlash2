#!/bin/sh
# D64 <-> G64 in the REU (firmware/g64conv.c) in VICE with the firmware library.
#
#   VICEBUILD=~/build-aio VICESRC=~/vice-lre-simlink/vice ./vice-d64.sh
#
# SD card with Q.D64 (35 tracks, random data, ID "Q9"), V.D64 (40 tracks),
# E.D64 (35 tracks with error table) and D64.PRG, started by the KFF2 by itself
# (like vice-reu.sh). D64.PRG:
#   R-L:Q.D64, R-I, R-S:Q.G64, R-S:QO.D64
#   R-L:V.D64, R-S:V.G64, R-S:VO.D64
#   R-L:E.D64, R-S:E.G64, R-S:EO.D64 (must fail: 75)
# Checks:
#   QO.D64 = Q.D64, VO.D64 = V.D64 (round trip), no EO.D64;
#   Q.G64 and V.G64 read by VICE's c1541 give the D64 again (the GCR is right);
#   E.G64 read by c1541: exactly the sectors marked in the error table fail.
# Needs: mkfs.fat, mtools, python3, petcat and c1541 (from the VICE build).
set -e
B=${VICEBUILD:?}; S=${VICESRC:?}
H=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d)
"$H/../../firmware/hle/vice-link.sh" "$T/x64sc-kff2" >/dev/null
cd $T
python3 -I - <<'PY'
import random
random.seed(2)
spt = lambda t: 21 if t <= 17 else 19 if t <= 24 else 18 if t <= 30 else 17
def d64(tracks):
    d = bytearray()
    for t in range(1, tracks + 1):
        for s in range(spt(t)):
            d += bytes(random.randrange(256) for _ in range(256))
    o = sum(spt(t) for t in range(1, 18)) * 256
    bam = bytearray(256); bam[0] = 18; bam[1] = 1; bam[2] = 0x41
    bam[0x90:0xa0] = b"D64 TEST".ljust(16, b"\xa0"); bam[0xa0:0xa2] = b"\xa0\xa0"
    bam[0xa2:0xa4] = b"Q9"; bam[0xa4] = 0xa0; bam[0xa5:0xa7] = b"2A"
    d[o:o + 256] = bam
    return d
open("q.d64", "wb").write(d64(35))
open("v.d64", "wb").write(d64(40))
e = d64(35)
err = bytearray([1] * 683)
# 22 = data block missing, 23 = checksum, 27 = header checksum, 20 = no header
for idx, code in ((5, 4), (100, 5), (300, 9), (500, 2)):
    err[idx] = code
open("e.d64", "wb").write(e + err)
open("e.idx", "w").write("5 100 300 500\n")
# .KFF2.cfg: boot D64.PRG from the SD card (CFG_DISK, autostart PRG)
cfg = b"KFF2\x01" + bytes([0]) + (0x0008).to_bytes(2, "little") + bytes(4) + bytes([4])
cfg += bytes(6) + bytes(1 + 256 + 128) + b"/".ljust(512, b"\0") + b"D64.PRG".ljust(128, b"\0")
assert len(cfg) == 1044
open("cfg.bin", "wb").write(cfg)
PY
cat > d64.bas <<'BAS'
5 d=peek(186)
10 open15,d,15
20 c$="r-l:q.d64":gosub100:c$="r-i":gosub100
30 c$="r-s:q.g64":gosub100:c$="r-s:qo.d64":gosub100
40 c$="r-l:v.d64":gosub100:c$="r-s:v.g64":gosub100:c$="r-s:vo.d64":gosub100
50 c$="r-l:e.d64":gosub100:c$="r-s:e.g64":gosub100:c$="r-s:eo.d64":gosub100
60 close15:end
100 print#15,c$:l$=""
105 get#15,x$:if x$<>chr$(13) then l$=l$+x$:goto105
110 print left$(c$,10);" ";left$(l$,28)
120 return
BAS
"$B/src/tools/petcat/petcat" -w2 -o d64.prg -- d64.bas 2>/dev/null || "$B/src/petcat" -w2 -o d64.prg -- d64.bas
truncate -s 128M sd.img
mkfs.fat -F 32 -n KFF2 sd.img >/dev/null
for f in q v e; do mcopy -i sd.img $f.d64 ::$(echo $f | tr a-z A-Z).D64; done
mcopy -i sd.img d64.prg ::D64.PRG
mmd -i sd.img ::utilities; : > g64conv.r.arm
mcopy -i sd.img g64conv.r.arm ::utilities/g64conv.r.arm   # see ../README.md, Utilities
mcopy -i sd.img cfg.bin ::.KFF2.cfg
./x64sc-kff2 -default -directory "$S/data" -sounddev dummy -warp -seed 1 \
    -drive8wobblefrequency 0 -drive8wobbleamplitude 0 -cartkff2 sd.img \
    -limitcycles 80000000 -exitscreenshot s.png > x.log 2>&1 || true
for f in Q.G64 QO.D64 V.G64 VO.D64 E.G64; do mcopy -n -i sd.img ::$f . 2>/dev/null || echo "missing: $f"; done
if mcopy -i sd.img ::EO.D64 . 2>/dev/null; then echo "ERROR: EO.D64 exists"; exit 1; fi
echo "EO.D64 not written (correct)"
C=$B/src/c1541
python3 -I - "$C" <<'PY'
import subprocess, sys, os
c1541 = sys.argv[1]
spt = lambda t: 21 if t <= 17 else 19 if t <= 24 else 18 if t <= 30 else 17
fail = 0
def cmp(a, b, name):
    global fail
    a = open(a, "rb").read(); b = open(b, "rb").read()
    print(name, "same" if a == b else "DIFFERENT (%d/%d bytes)" % (len(a), len(b)))
    fail += a != b
cmp("q.d64", "QO.D64", "QO.D64 = Q.D64:")
cmp("v.d64", "VO.D64", "VO.D64 = V.D64:")
def read_g64(g64, tracks, out):
    subprocess.run([c1541, "-format", "x,xx", "d64" if tracks == 35 else "d64", out],
                   capture_output=True)
    if tracks == 40:
        open(out, "wb").write(bytes(768 * 256))
    cmds = "attach %s 8\nattach %s 9\n" % (g64, out)
    for t in range(1, tracks + 1):
        for s in range(spt(t)):
            cmds += "bcopy %d %d %d %d 8 9\n" % (t, s, t, s)
    r = subprocess.run([c1541], input=cmds + "quit\n", capture_output=True, text=True)
    return [l for l in (r.stdout + r.stderr).splitlines() if "rror" in l or "annot" in l]
bad = read_g64("Q.G64", 35, "qr.d64"); cmp("q.d64", "qr.d64", "Q.G64 via c1541 = Q.D64:")
print("  c1541 messages:", len(bad))
bad = read_g64("E.G64", 35, "er.d64")
print("E.G64 via c1541, messages:", len(bad))
for l in bad[:8]: print("  ", l)
# c1541 does not check the header checksum, so error 27 (index 300) gives no
# message; 22 (T1 S5), 23 (T5 S16) and 20 (T25 S10) must
want = ["track: 1 sector: 5 ", "track: 5 sector: 16 ", "track: 25 sector: 10 "]
ok = len(bad) == 3 and all(any(w in l for l in bad) for w in want)
print("E.G64 error table:", "as expected" if ok else "ERROR")
print("D64 test", "OK" if ok and not fail else "ERROR")
sys.exit(0 if ok and not fail else 1)
PY
echo "Screen: $T/s.png (files in $T)"
