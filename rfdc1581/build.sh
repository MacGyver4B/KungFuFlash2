#!/bin/sh
# build.sh - RFDC1581 (xa, python3). Output in $OUT (default /tmp/rfdc1581-build).
#   rfdc1581.prg, rfdc1581-format.prg
# STAMP (env) - build stamp, default JJMMTT-HHMM now
set -e
R=$(cd "$(dirname "$0")" && pwd)
O=${OUT:-/tmp/rfdc1581-build}
mkdir -p "$O"
cd "$O"
cp "$R"/*.a65 "$R"/*.inc "$R"/*.py .
printf '#define STAMP "%s"\n' "${STAMP:-$(date +%y%m%d-%H%M)}" > stamp.inc
x() {
    xa "$@" > xa.log 2>&1 || true
    grep -v "Warning - Can't optimize" xa.log || true
    if grep -qi "error" xa.log; then echo "build error: $*" >&2; exit 1; fi
}
# read - drive frames (PAL), the C64 checksum loop / delay, receive of one unit (4 bytes)
python3 -I genrd.py 40 90 pal > /dev/null
python3 -I genck.py > /dev/null
python3 -I gendly.py 16
head -n 75 crr.inc > crr4.inc
x -l rfr5.lab -o rfr5.bin rfr5.a65
x -DSLOWREAD=1 -l rfr5s.lab -o rfr5s.bin rfr5.a65
# write - packet routines (units of 4 bytes), NTSC and PAL drive code (the C64 part is the
# same; the C64 waits 31 / 21 cycles before the pairs - CD). Units also while writing - the WD
# bytes in the packet routine in windows from the measured data rate (genp.py)
python3 -I genp.py 68 ntsc 31 > /dev/null
x -DNSIDE=160 -l rfgn.lab -o rfgn.bin rfg.a65
python3 -I genp.py 70 pal 21 > /dev/null
x -DNSIDE=160 -l rfg.lab -o rfg.bin rfg.a65
# format
x -l rff.lab -o rff.bin rff.a65
# measuring tool fdc1581-fenster.prg (timing of the drive CPU and the WD177x)
x -l fdcdrv.lab -o fdcdrv.bin fdcdrv.a65
x -l fdcfenster.lab -o fdc1581-fenster.prg fdcfenster.a65
# fine version of the late read (D in steps of 1 cycle)
x -DFINE=1 -l fdcdrvf.lab -o fdcdrvf.bin fdcdrv.a65
x -DFINE=1 -l fdcfein.lab -o fdc1581-fein.prg fdcfenster.a65
# fdc1581-frame.prg - which read plan suits the drive (frame variants, speed)
python3 -I genfr.py > frfr.inc
x -l frdrv.lab -o frdrv.bin frdrv.a65
x -DFRAME=1 -l frfenster.lab -o fdc1581-frame.prg fdcfenster.a65
# fdc1581-zeit.prg - DRQ stamps of 4 revolutions, saved as 1581ZEIT (zeit81.py)
x -l zdrv.lab -o zdrv.bin zdrv.a65
x -DZEIT=1 -l zfenster.lab -o fdc1581-zeit.prg fdcfenster.a65
# C64
x -l rfdc1581.lab -o rfdc1581.prg rfdc1581.a65
x -DFORMAT=1 -l rfdc1581-format.lab -o rfdc1581-format.prg rfdc1581.a65
# test build: read only with the fallback (slow) way - for drives whose WD timing differs
x -DSLOWREAD=1 -l rfdc1581-slow.lab -o rfdc1581-slow.prg rfdc1581.a65
python3 -I - <<'P'
import os
def lab(f): return {l.split(',')[0].strip(): int(l.split(',')[1], 16) for l in open(f) if l.strip()}
for b in ('rfg', 'rfgn'):
    n = os.path.getsize(b + '.bin'); assert 0x300 + n <= 0xbef, (b, hex(0x300 + n))
    dl = lab(b + '.lab')
    assert dl['init'] <= 0xb00, (b, hex(dl['init']))
    assert dl['pokce'] - dl['pokcs'] <= 0x18, 'pokc too long'
    assert dl['kcalv'] == 0x303 and dl['kres'] == 0x306, b
dl = lab('rfr5.lab')            # branches in timed code must not cross a page (+1 cycle)
for a, b in (('pwc', 'pwce'), ('bdec', 'sbe'), ('sdl', 'sdl'), ('sbu', 'sdy'), ('okt', 'tbuf')):
    assert dl[a] >> 8 == (dl[b] + 3) >> 8, ('page', a)
assert dl['tbuf'] & 3 == 0
for f in ('rfdc1581', 'rfdc1581-format'):
    l = lab(f + '.lab')
    assert l['progend'] <= 0x5500, (f, hex(l['progend']))
    if 'pk' in l:
        for k in ('pk', 'pg0'):
            assert l[k] >> 8 == (l[k] + 4) >> 8, k
        for t in ('t0', 't1', 't2', 't3'):
            assert l[t] & 0xff == 0, t
    print('%s end %04x' % (f, l['progend']))
P
ls -l "$O"/*.prg
