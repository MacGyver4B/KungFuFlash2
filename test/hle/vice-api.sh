#!/bin/sh
# Utility API in VICE with the test utility apitest (test/apitest, linked into
# the HLE library): all item types and the services clock, folder, files and
# program start.
#
#   VICEBUILD=~/build-aio VICESRC=~/vice-lre-simlink/vice ./vice-api.sh
#
# SD card: /utilities with apitest.arm, dirsort.arm, g64conv.r.arm (empty, see
# firmware/hle/README.md), folder /api with test.xyz (a D64) and test.tst
# (kffutest.prg). Keys at fixed points (see test/README.md): in menuLoop after
# waitRelease() and at the start of waitKey() (message with "press a key").
#   F3, Return        U  "API test: clock+folder" - clock set, /apitest, message
#   Space             back to the menu
#   Down, Return      into /api
#   Down, Return      M  on test.xyz - test.d64 created and opened
#   Return            ".." of the D64 back to /api
#   Down x3, Shift+Return, Down x3, Return
#                     F  "API test: file option" on test.d64 - message
#   Space             back to the menu (cursor on test.d64)
#   Up, Return        O  on test.tst - copied to APITEST.PRG and started
# Checks: files and their FAT time stamps, the clock in the files, path and
# file in the messages, runs with the same settings give the same screen.
# Needs: mkfs.fat, mtools, python3.
set -e
B=${VICEBUILD:?}; S=${VICESRC:?}
H=$(cd "$(dirname "$0")" && pwd)
LB=$H/../../launcher/build/KungFuLauncher_v2.XX
T=$(mktemp -d)
"$H/../../firmware/hle/vice-link.sh" "$T/x64sc-kff2" >/dev/null
cd $T
python3 -I - "$LB" <<'PY'
import sys
lbl = {}
for line in open(sys.argv[1] + ".bin.lbl"):
    f = line.split()
    lbl[f[2]] = int(f[1], 16)
b = open(sys.argv[1] + ".bin", "rb").read()
w, i = lbl["._waitRelease"], lbl["._menuLoop"] - 0x8000
menu = 0x8000 + b.index(bytes([0x20, w & 0xff, w >> 8]), i) + 3
key = lbl["._waitKey"]
# (anchor, keys); every step first dumps the screen to the monitor log
steps = [("M", r"\x86"), ("M", r"\x0d"), ("W", r"\x20"), ("M", r"\x11\x0d"),
         ("M", r"\x11\x0d"), ("M", r"\x0d"), ("M", r"\x11\x11\x11\x8d"),
         ("M", r"\x11\x11\x11\x0d"), ("W", r"\x20"), ("M", r"\x91\x0d")]
out, seen = [], {"M": 0, "W": 0}
for n, (kind, keys) in enumerate(steps, 1):
    out.append("trace exec $%04x" % (menu if kind == "M" else key))
    if seen[kind]:
        out.append("ignore %d %d" % (n, seen[kind]))
    seen[kind] += 1
    out.append('command %d "disable %d; m 0400 07e7; keybuf %s"' %
               (n, n, keys.replace("\\", "\\\\")))
open("mon.txt", "w").write("\n".join(out) + "\n")
PY
: > empty
run() {    # run <number>
    N=$1
    rm -f sd$N.img
    truncate -s 128M sd$N.img
    mkfs.fat -F 32 -n KFF2 sd$N.img >/dev/null
    mmd -i sd$N.img ::utilities ::api
    for u in apitest.arm dirsort.arm g64conv.r.arm; do
        mcopy -i sd$N.img empty ::utilities/$u
    done
    mcopy -i sd$N.img "$H/../reu/t.d64" ::api/test.xyz
    mcopy -i sd$N.img "$H/../kffu/kffutest.prg" ::api/test.tst
    ./x64sc-kff2 -default -directory "$S/data" -sounddev dummy -warp -seed 1 \
        -drive8wobblefrequency 0 -drive8wobbleamplitude 0 \
        -moncommands mon.txt -monlog -monlogname mon$N.log -cartkff2 sd$N.img \
        -limitcycles 80000000 -exitscreenshot s$N.png > x$N.log 2>&1 || true
}
run 1; run 2
ok=1
cmp -s s1.png s2.png || { echo "ERROR: runs differ"; ok=0; }
mcopy -n -i sd1.img ::api/test.d64 ::api/APITEST.PRG ::apitest/time.txt \
    ::apitest/m.txt ::apitest/o.txt . 2>/dev/null || true
mdir -i sd1.img ::api > dir.txt
python3 -I - "$H" <<'PY' || ok=0
import re, sys
h = sys.argv[1]
ok = True
def check(name, res):
    global ok
    print("%-44s %s" % (name, "ok" if res else "ERROR"))
    ok &= bool(res)
def read(f):
    try:
        return open(f, "rb").read()
    except OSError:
        return b""
check("M: test.d64 = test.xyz", read("test.d64") == read(h + "/../reu/t.d64"))
check("O: APITEST.PRG = test.tst", read("APITEST.PRG") == read(h + "/../kffu/kffutest.prg"))
check("U: /apitest/time.txt", read("time.txt") == b"16.12.2026 12:00:00")
check("M: clock in /apitest/m.txt", read("m.txt").startswith(b"clock 16.12.2026 12:00:"))
check("O: clock in /apitest/o.txt", read("o.txt").startswith(b"clock 16.12.2026 12:00:"))
d = open("dir.txt").read()
for f in ("d64", "PRG"):
    check("FAT time of %s 2026-12-16 12:00" % f,
          re.search(r"\s%s\s+\d+ 2026-12-16  12:00" % f, d))
def sc(c):
    c &= 0x7f
    return chr(96 + c) if 1 <= c <= 26 else chr(c) if 32 <= c <= 90 else "."
text = ""
for line in open("mon1.log", errors="replace"):
    m = re.match(r">C:([0-9a-f]{4})((?:  ?[0-9a-f]{2})+)", line)
    if m:
        text += "".join(sc(int(x, 16)) for x in m.group(2).split())
check("U: message, clock set, path /", "Clock was not set, set now" in text and
      "Path: /" + " " * 10 in text)
check("F: message with path /api and test.d64", "Path: /api" in text and
      "File: test.d64" in text)
sys.exit(0 if ok else 1)
PY
if [ $ok = 1 ]; then
    echo "API test OK (screen: $T/s1.png, expected KFFU TEST OK, DEVICE 9)"
else
    echo "ERROR (files in $T)"; exit 1
fi
