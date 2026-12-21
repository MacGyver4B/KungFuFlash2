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
# write - frames (11 WD bytes + one unit of 4 bytes) and the stream, NTSC and PAL drive code,
# C64 units for both (genwr.py)
python3 -I genwr.py ntsc > /dev/null
x -DNSIDE=160 -l rfwn.lab -o rfwn.bin rfw.a65
python3 -I genwr.py pal > /dev/null
x -DNSIDE=160 -l rfw.lab -o rfw.bin rfw.a65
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
for b in ('rfw', 'rfwn'):
    dl = lab(b + '.lab')
    assert dl['codeend'] <= 0xb00 and dl['init'] == 0xb00, (b, hex(dl['codeend']))
    assert dl['g3'] + 30 <= 0xba8, (b, 'init runs into the tables')
    assert dl['kcalv'] == 0x303 and dl['kres'] == 0x306 and dl['tam'] == 0x307 and dl['fall'] == 0x31b, b
    assert dl['pmt'] >> 8 == (dl['pmt'] + 0x29) >> 8, (b, 'pmh crosses a page')
    # taken branches in timed code - no page cross (+1 cycle)
    for a, c in (('pwc', 'pwce'), ('sbn', 'sbn')):
        assert dl[a] >> 8 == (dl[c] + 3) >> 8, (b, 'page', a)
dl = lab('rfr5.lab')            # branches in timed code must not cross a page (+1 cycle)
for a, b in (('pwc', 'pwce'), ('bdec', 'sbe'), ('sdl', 'sdl'), ('sbu', 'sdy'), ('okt', 'tbuf')):
    assert dl[a] >> 8 == (dl[b] + 3) >> 8, ('page', a)
assert dl['tbuf'] & 3 == 0
for f in ('rfdc1581', 'rfdc1581-format'):
    l = lab(f + '.lab')
    assert l['progend'] <= 0x5500, (f, hex(l['progend']))
    if 'pk' in l:
        assert l['utail'] >> 8 == l['utend'] >> 8, 'utail crosses a page'
        assert l['pk'] >> 8 == (l['cpkp'] + 1) >> 8, 'pk .. type check crosses a page'
        assert l['cpkne'] - l['cpkn'] <= l['pst'] - l['cpkp'], 'NTSC unit longer than the room' 
        for t in ('t0', 't1', 't2', 't3'):
            assert l[t] & 0xff == 0, t
    print('%s end %04x' % (f, l['progend']))
P
ls -l "$O"/*.prg
