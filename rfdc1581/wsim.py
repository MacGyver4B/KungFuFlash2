#!/usr/bin/env python3
"""wsim.py - RFDC1581 write (time mark protocol), cycle exact: 1581 drive code (rfw.bin, built with NSIDE = TRACKS) and
the C64 write loop (rfdc1581.prg ws0 .. send, with REU) on two py65 CPUs, bus lines, CIA FLAG,
a WD1772 model (write sector with a drifting data rate, the service limit of 47 cycles, verify,
read address, seek). Checks - the data on the disk against the image, Lost Data / early writes,
the distance of every drive sample to the nearest change of the C64's lines (drive cycles).
wsim.py BUILD TRACKS [seed] [pmin pmax] - BUILD with rfw.bin/.lab (NSIDE = TRACKS) and
rfdc1581.prg/.lab. Env - IMG D81 (REU content, default random), PPM C64 clock off, CSKEW C64
start (C64 cycles)."""
import sys, random, bisect, os
from py65.devices.mpu6502 import MPU

B = sys.argv[1]; TRACKS = int(sys.argv[2]); SEED = int(sys.argv[3]) if len(sys.argv) > 3 else 1
PMIN = float(sys.argv[4]) if len(sys.argv) > 4 else 63.3
PMAX = float(sys.argv[5]) if len(sys.argv) > 5 else 64.3
rnd = random.Random(SEED)
SYSN = os.environ.get('SYS', 'pal')
R = 2e6 / ((985248.0 if SYSN == 'pal' else 1022727.0) * (1 + float(os.environ.get('PPM', 0)) * 1e-6))
REV = 400000
LIM = 47

def labels(f):
    return {l.split(',')[0].strip(): int(l.split(',')[1], 16) for l in open(f) if l.strip()}
dl = labels(B + '/rfw.lab'); cl = labels(B + '/rfdc1581.lab')

class Bus:
    def __init__(s):
        s.drv = 0; s.c64 = 0x07
        s.hist = [(0.0, 1, 1)]
        s.chist = [0.0]                 # times the C64 changed its line outputs
        s.flag_t = None
    def lines(s):
        d = 0 if (s.drv & 2) or (s.c64 & 0x20) else 1
        c = 0 if (s.drv & 8) or (s.c64 & 0x10) else 1
        return d, c
    def upd(s, t):
        d, c = s.lines()
        if (d, c) != s.hist[-1][1:]:
            s.hist.append((t, d, c))
    def at(s, t):
        h = s.hist[-64:]
        k = bisect.bisect_right([x[0] for x in h], t) - 1
        return h[k][1], h[k][2]
bus = Bus()

UNF = os.environ.get('UNF')                 # the disk is not formatted (read address finds nothing)
LOGW = [float(x) for x in os.environ.get('LOGW', '0 -1').split()]
IMGD = open(os.environ['IMG'], 'rb').read() if os.environ.get('IMG') else None
if IMGD is None:
    r = random.Random(SEED * 7)
    b = bytearray()
    for n in range(TRACKS):
        for s_ in range(10):
            if (n + s_) % 4 == 1: b += bytes(512)
            elif (n + s_) % 7 == 2: b += bytes(300) + bytes(r.randrange(256) for _ in range(212))
            else: b += bytes(r.randrange(256) for _ in range(512))
    IMGD = bytes(b)

def hd(): return dm.m[0x4000] & 1          # side field (head 1 = 0)

class WD:
    def __init__(s):
        s.end = 0; s.kind = 'x'; s.track = 0; s.sect = 1; s.dreg = 0; s.ld = 0
        s.disk = {}; s.early = 0; s.lds = []; s.lat = []; s.skew = {}
        s.fmt = {}; s.wtlat = []; s.wtld = []
    def id_time(s, t, sec):
        sk = s.skew.setdefault((s.track, hd()), rnd.randrange(REV))
        a = (sec - 1) * 38000 + sk
        x = t - (t % REV) + a % REV
        while x < t + 100: x += REV
        return x
    def cmd(s, t, v):
        s.ld = 0
        if v & 0xf0 == 0xa0:                     # write sector
            ti = s.id_time(t, s.sect)
            per = rnd.uniform(PMIN, PMAX); dv = rnd.uniform(-0.05, 0.05)
            s.drq = [ti + 2 * 64]                # byte 0 - DRQ after the ID, needed before the DAM
            x = ti + (22 + 16) * per
            sh = []
            for k in range(512):
                sh.append(x)
                dv = max(-0.05, min(0.05, dv + rnd.uniform(-0.01, 0.01)))
                per += dv
                if per < PMIN or per > PMAX: dv = -dv; per = max(PMIN, min(PMAX, per))
                x += per
            s.dlim = [ti + 11 * 64] + [sh[k - 1] + LIM for k in range(1, 512)]
            s.drq += [sh[k - 1] for k in range(1, 512)]
            s.n = 0; s.buf = bytearray(512); s.kind = 'wr'
            s.end = sh[-1] + 4 * 64
            s.key = (s.track, hd(), s.sect)
        elif v & 0xf0 == 0x80:                   # read sector (verify - data not read)
            ti = s.id_time(t, s.sect)
            s.end = ti + 2800 + 512 * 64 + 200; s.kind = 'rd'
        elif v & 0xf0 == 0xf0:                   # write track - from the index to the index
            sk = s.skew.setdefault((s.track, hd()), rnd.randrange(REV))
            ix = (sk - 25000) % REV
            idx = t - (t % REV) + ix
            while idx < t + 200: idx += REV
            s.per = rnd.uniform(PMIN, PMAX)
            s.drqt = t + 30; s.tx = idx; s.first = True; s.pend = True
            s.wt = bytearray(); s.end = idx + REV; s.kind = 'wt'; s.wtkey = (s.track, hd()); s.wtld0 = 0
        elif v & 0xf0 == 0xc0 and UNF and not s.fmt.get((s.track, hd())):   # read address, no IDs
            s.end = t + 6 * REV; s.kind = 'idf'; s.n = 6
        elif v & 0xf0 == 0xc0:                   # read address
            best = min(range(1, 11), key=lambda q: s.id_time(t, q))
            ti = s.id_time(t, best)
            s.idq = [ti + 64 * k for k in range(6)]; s.idd = bytes([s.track, hd(), best, 2, 0, 0]); s.n = 0
            s.end = s.idq[-1] + 150; s.kind = 'id'
        elif v & 0xf0 == 0x10:                   # seek
            s.track = s.dreg; s.end = t + 6000; s.kind = 'x'
        elif v & 0xf0 == 0x00:                   # restore
            s.track = 0; s.end = t + 6000; s.kind = 'x'
        else:
            s.end = t + 2000; s.kind = 'x'
    def wtadv(s, t):                            # write track - bytes missed up to t (the WD writes 0)
        while s.kind == 'wt' and s.pend and s.tx < s.end:
            dl = s.tx if s.first else s.drqt + LIM
            if t <= dl: break
            s.ld = 1; s.wtld0 += 1
            s.wt.append(0); s.first = False; s.drqt = s.tx; s.tx += s.per
    def finish(s, t):
        if s.kind == 'wt':
            s.wtadv(t)
            if t >= s.end:
                trk, side = s.wtkey
                want = bytearray([0x4e] * 32)
                for q in range(1, 11):
                    want += bytes([0] * 12 + [0xf5] * 3 + [0xfe, trk, side, q, 2, 0xf7] + [0x4e] * 22 + [0] * 12
                                  + [0xf5] * 3 + [0xfb] + [0] * 512 + [0xf7] + [0x4e] * 35)
                ok = bytes(s.wt[:len(want)]) == bytes(want) and not s.wtld0
                s.fmt[s.wtkey] = ok
                if not ok: s.wtld.append((s.wtkey, s.wtld0))
                s.kind = 'x'
            return
        if s.kind == 'wr' and t >= s.end:
            if s.n < 512: s.ld = 1
            s.disk[s.key] = bytes(s.buf)
            if s.ld: s.lds.append(s.key)
            s.kind = 'x'
    def rstat(s, t):
        s.finish(t)
        b = 1 if t < s.end else 0
        if s.kind == 'wt' and s.pend and t >= s.drqt and t < s.end: b |= 2
        if s.kind == 'idf' and t >= s.end: b |= 0x10
        if s.kind == 'wr' and s.n < 512 and t >= s.drq[s.n]:
            if t > s.dlim[s.n]:
                s.ld = 1                         # missed - the WD writes 0 and goes on
                while s.n < 512 and t > s.dlim[s.n]: s.n += 1
            if s.n < 512 and t >= s.drq[s.n]: b |= 2
        if s.kind == 'id' and s.n < 6 and t >= s.idq[s.n]: b |= 2
        return b | (4 if s.ld else 0)
    def wdata(s, t, v):
        s.dreg = v
        if s.kind == 'wt':
            s.wtadv(t)
            if t >= s.end: return
            if t < s.drqt: s.early += 1; return
            if not s.first: s.wtlat.append(t - s.drqt)
            s.wt.append(v); s.first = False
            s.drqt = s.tx; s.tx += s.per * (2 if v == 0xf7 else 1)
            return
        if s.kind != 'wr' or t >= s.end: return
        while s.n < 512 and t > s.dlim[s.n]:
            s.ld = 1; s.n += 1
        if s.n >= 512: return
        if t < s.drq[s.n]:
            s.early += 1; return
        s.lat.append(t - s.drq[s.n])
        s.buf[s.n] = v; s.n += 1
    def rdata(s, t):
        if s.kind == 'id' and s.n < 6:
            v = s.idd[s.n]; s.n += 1; return v
        return 0
wd = WD()

class DMem:
    def __init__(s):
        s.m = bytearray(65536); s.t = 0
    def __getitem__(s, a):
        if isinstance(a, slice): return [s[i] for i in range(*a.indices(65536))]
        if a == 0x6000: return wd.rstat(s.t)
        if a == 0x6003: return wd.rdata(s.t)
        if a == 0x4001:
            d, c = bus.at(s.t)
            if s.pc in SAMPC:
                SAMP.append(s.t); SAMPP.append(s.pc)
                if LOGW[0] <= s.t <= LOGW[1]: print('%9.1f D sample pc=%04x d=%d c=%d' % (s.t, s.pc, d, c))
            return (s.m[a] & 0xfa) | (0 if d else 1) | (0 if c else 4)
        return s.m[a]
    def __setitem__(s, a, v):
        if a == 0x4001:
            if LOGW[0] <= s.t <= LOGW[1]: print('%9.1f D PB=%02x' % (s.t, v))
            bus.drv = v; bus.upd(s.t)
        elif a == 0x6000: wd.cmd(s.t, v)
        elif a == 0x6002: wd.sect = v
        elif a == 0x6003: wd.wdata(s.t, v)
        elif a == 0x400c:
            bus.flag_t = s.t + 16
            SDRT.append((s.t, s.pc))
            if LOGW[0] <= s.t <= LOGW[1]: print('%9.1f D SDR' % s.t)
        s.m[a] = v
dm = DMem()
img = open(B + '/rfw.bin', 'rb').read()
dm.m[0x300:0x300 + len(img)] = img
dm.pc = 0

REUM = bytearray(IMGD) + bytes(16 * 1024 * 1024 - len(IMGD))
class CMem:
    def __init__(s):
        s.m = bytearray(65536); s.t = 0; s.pc = 0
    def __getitem__(s, a):
        if isinstance(a, slice): return [s[i] for i in range(*a.indices(65536))]
        if a == 0xdd00:
            d, c = bus.at(s.t * R)
            return (bus.c64 & 0x3f) | (c << 6) | (d << 7)
        if a == 0xdc0d:
            td = s.t * R
            f = bus.flag_t is not None and bus.flag_t <= td
            if f: bus.flag_t = None
            return 0x90 if f else 0
        return s.m[a]
    def __setitem__(s, a, v):
        if a == 0xdd00:
            if s.pc in (CPKP + 3, CPKS + 3): FIRSTW.append((s.t * R, s.pc == CPKS + 3))
            if s.pc in PAIRPC: PW.append((s.t * R, PAIRPC[s.pc]))
            if LOGW[0] <= s.t * R <= LOGW[1]: print('%9.1f C PA2=%02x pc=%04x' % (s.t * R, v, C.pc))
            if (v ^ bus.c64) & 0x30: bus.chist.append(s.t * R)
            bus.c64 = v; bus.upd(s.t * R)
        if a == 0xdf01 and v & 0x80:            # REU -> C64
            m = s.m
            ca = m[0xdf02] | m[0xdf03] << 8; ra = m[0xdf04] | m[0xdf05] << 8 | m[0xdf06] << 16
            n = m[0xdf07] | m[0xdf08] << 8
            s.m[ca:ca + n] = REUM[ra:ra + n]
        s.m[a] = v
cm = CMem()
prg = open(B + '/rfdc1581.prg', 'rb').read()
la = prg[0] | prg[1] << 8
cm.m[la:la + len(prg) - 2] = prg[2:]

# drive sample instructions - every lda/eor PB in the frame and the stream except the K read
SAMPC = set(); SAMP = []; SAMPP = []; SDRT = []; FIRSTW = []; PW = []
def scan(lo, hi, skip_first):
    out = []; a = lo
    while a < hi:
        if dm.m[a] in (0xad, 0x4d) and dm.m[a + 1] == 0x01 and dm.m[a + 2] == 0x40: out.append(a)
        a += 1
    return set(out[1:] if skip_first else out)
SAMPC = scan(dl['fwr'], dl['fend'], True) | scan(dl['sbl'], dl['sexit'], False)

# C64 pair writes of the frame unit (sta PA2 in cpkp, in order)
PAIRPC = {}
a = cl['cpkp']; n = 0
while n < 16:
    if cm.m[a] == 0x8d and cm.m[a + 1] == 0x00 and cm.m[a + 2] == 0xdd:
        PAIRPC[a] = n; n += 1; a += 3
    else:
        a += 1
# K - the drive's fold of the constant PB bits; the C64 tables swapped as main does
k = 0x20 & 0xfa
kk = (((((k << 1) ^ k) << 3) ^ k) << 1 ^ k) & 0xff
for nm in ('t0', 't1', 't2', 't3'):
    base = cl[nm]
    t = cm.m[base:base + 256]
    cm.m[base:base + 256] = bytes(t[y ^ kk] for y in range(256))
# NTSC/PAL - PAL patch of pg0 (as the copy code does)
if SYSN != 'pal':                       # NTSC unit over the PAL one (as the copy code does)
    n_ = cl['cpkne'] - cl['cpkn']
    cm.m[cl['cpkp']:cl['cpkp'] + n_] = cm.m[cl['cpkn']:cl['cpkn'] + n_]
# track count - cmp #NSIDE after ws1 (inc side / lda side / cmp #)
a = cl['ws1']
assert cm.m[a] == 0xee and cm.m[a + 3] == 0xad and cm.m[a + 6] == 0xc9, 'ws1'
cm.m[a + 7] = TRACKS
STOPC = cl['kernon']

D = MPU(memory=dm); D.pc = 0x300; D.sp = 0xf0
C = MPU(memory=cm); C.sp = 0xf0; C.pc = cl['ws0']
for v in ('side', 'reua'):
    cm.m[cl[v]] = 0
cm.m[cl['reua'] + 1] = 0; cm.m[cl['reua'] + 2] = 0
cm.m[0xdd00] = 0x07; C.p |= 0x04
DSTOP = 0x0200
dm.m[0x200] = 0x4c; dm.m[0x201] = 0x00; dm.m[0x202] = 0x02
D.memory[0x1f1] = 0xff; D.memory[0x1f2] = 0x01

DIO = {0x4001, 0x400c, 0x400e, 0x4000, 0x6000, 0x6001, 0x6002, 0x6003, 0x4003, 0x4004, 0x4005, 0x400d, 0x4008}
CIO = {0xdd00, 0xdc0d}
def io_time(mpu, mem, ios):
    op = mem.m[mpu.pc]
    n = mpu.cycletime[op]
    if mpu.instruct[op].__name__ in ('inst_0x20', 'inst_0x4c', 'inst_0x6c'):
        return None, n
    a = mem.m[(mpu.pc + 1) & 0xffff] | mem.m[(mpu.pc + 2) & 0xffff] << 8
    for idx in (0, mpu.x, mpu.y):
        if (a + idx) & 0xffff in ios:
            return n - 1, n
    return None, n

dt = 0.0; ct = float(os.environ.get('CSKEW', 20000))
CPKS = cl['cpks']; CPKP = cl['cpkp']; ENT = {}; ODD = []
DBG = int(os.environ.get('DBG', 0))
WATCH = {dl[k]: k for k in os.environ.get('WK', 'header final wsone alloc sbst freesl nside vr2 pmiss').split()} if DBG else {}
WC = {cl[k]: k for k in ('send', 'fetch', 'usx')} if DBG else {}
def zv(*names):
    return ' '.join('%s=%02x' % (n, dm.m[dl[n]]) for n in names)
TMAX = float(os.environ.get('TMAX', 4e8))
while dt < TMAX:
    if C.pc == STOPC and D.pc == DSTOP: break
    di, dn = io_time(D, dm, DIO)
    ci, cn = io_time(C, cm, CIO)
    dk = dt + (di if di is not None else 0)
    ck = (ct + (ci if ci is not None else 0)) * R
    if DBG and D.pc in WATCH and dk <= ck:
        print('%9.0f D %-7s %s rxp=%02x%02x' % (dt, WATCH[D.pc], zv('trn', 'rc', 'rst', 'gl', 'gr', 'mul', 'muh', 'drl', 'drh', 'ma', 'mcnt', 'secn', 'sum', 'fqr', 'fqw'),
              dm.m[dl['rxp'] + 1], dm.m[dl['rxp']]))
    if DBG and C.pc in WC and dk > ck:
        print('%9.0f C %-7s si=%d' % (ct * R, WC[C.pc], cm.m[0xfa]))
    if C.pc in (CPKS, CPKP) and dk > ck:
        inf = 'frame' if dl['pwc'] <= D.pc < dl['fend'] + 3 else 'other'
        ENT[(C.pc == CPKS, inf)] = ENT.get((C.pc == CPKS, inf), 0) + 1
        if C.pc == CPKP and inf == 'other' and len(ODD) < 5:
            inv = sorted((v, k) for k, v in dl.items() if 0x300 <= v < 0x1000)
            i = bisect.bisect_right([x[0] for x in inv], D.pc) - 1
            ODD.append('%.0f %s+%d' % (ct * R, inv[i][1], D.pc - inv[i][0]))
    if (dk <= ck or C.pc == STOPC) and D.pc != DSTOP:
        dm.t = dt + (di if di is not None else dn - 1); dm.pc = D.pc
        c0 = D.processorCycles; D.step(); dt += D.processorCycles - c0
    else:
        cm.t = ct + (ci if ci is not None else cn - 1); cm.pc = C.pc
        c0 = C.processorCycles; C.step(); ct += C.processorCycles - c0
wd.finish(1e18)

# results
ok = True
res = dm.m[0xb08:0xb08 + TRACKS]
for n in range(TRACKS):
    trk, h = n // 2, (n % 2)            # n even - head 1 (side field 0)
    bad = []
    for s_ in range(1, 11):
        want = IMGD[n * 5120 + (s_ - 1) * 512:n * 5120 + s_ * 512]
        got = wd.disk.get((trk, h, s_))
        if got != want:
            bad.append(s_)
            if os.environ.get('DIFF') and got:
                d = [i for i in range(512) if got[i] != want[i]]
                print('  track %d sector %d - %d bytes differ, first %s' % (n, s_, len(d), d[:8]), got[d[0]:d[0]+8].hex(), want[d[0]:d[0]+8].hex())
    print('track %3d res %02x %s' % (n, res[n], ('BAD %s' % bad) if bad else 'ok'))
    if bad or res[n]: ok = False
ts = sorted(bus.chist)
mg = []
import collections
bypc = collections.defaultdict(list)
for t, pc in zip(SAMP, SAMPP):
    k = bisect.bisect_right(ts, t)
    before = t - ts[k - 1] if k else 1e9
    after = ts[k] - t if k < len(ts) else 1e9
    mg.append(min(before, after))
    bypc[pc].append((before, after))
mg.sort()
if os.environ.get('MPC'):
    for pc in sorted(bypc):
        b = [x for x, y in bypc[pc]]; a = [y for x, y in bypc[pc]]
        print('pc %04x n %5d  after change min %.1f max %.1f   before next min %.1f' % (pc, len(b), min(b), max(b), min(a)))
print('drive done %s, C64 done %s, time %.3f s, samples %d, closest %s' % (D.pc == DSTOP, C.pc == STOPC, dt / 2e6, len(mg),
      ['%.1f' % x for x in mg[:6]]))
print('WD - LD sectors %s, early writes %d, max latency %.1f (limit %d)' % (wd.lds[:6], wd.early, max(wd.lat) if wd.lat else 0, LIM))
import collections
dd = collections.Counter()
si_ = 0
for tw, st_ in FIRSTW:
    while si_ + 1 < len(SDRT) and SDRT[si_ + 1][0] < tw: si_ += 1
    d = tw - SDRT[si_][0]
    if d < 200: dd[('S' if st_ else 'F', round(d))] += 1
print('first write - SDR', sorted(dd.items()))
if os.environ.get('SOFF2'):
    fpc = sorted(SAMPC & set(range(dl['fwr'], dl['fend'])))
    idx = {pc: i for i, pc in enumerate(fpc)}
    pwt = [t for t, i in PW]
    off = collections.defaultdict(list)
    for t, pc in zip(SAMP, SAMPP):
        if pc not in idx: continue
        i = idx[pc]
        k = bisect.bisect_right(pwt, t) - 1
        # the last pair write of index i before t, within 40 cycles
        while k >= 0 and PW[k][1] != i and t - pwt[k] < 60: k -= 1
        if k >= 0 and PW[k][1] == i and t - pwt[k] < 60:
            nx = pwt[k + 1] if k + 1 < len(pwt) else 1e18
            off[i].append((t - pwt[k], nx - t))
    for i in sorted(off):
        v = off[i]; print('S%-2d n %4d  after write %.1f..%.1f  before next min %.1f' % (i, len(v), min(a for a, b in v), max(a for a, b in v), min(b for a, b in v)))
if os.environ.get('SOFF'):
    # per frame unit - sample i minus C64 write i (all C64 pair writes in order)
    cw = sorted(bus.chist)
    fpc = sorted(SAMPC & set(range(dl['fwr'], dl['fend'])))
    idx = {pc: i for i, pc in enumerate(fpc)}
    off = collections.defaultdict(list)
    fw = [t for t, st_ in FIRSTW if not st_]
    import bisect as bs
    for t, pc in zip(SAMP, SAMPP):
        if pc not in idx: continue
        i = idx[pc]
        k = bs.bisect_right(fw, t) - 1
        if k < 0 or t - fw[k] > 480: continue
        j = bs.bisect_left(cw, fw[k] - 0.01)
        if j + i < len(cw): off[i].append(t - cw[j + i])
    for i in sorted(off):
        v = off[i]; print('S%-2d  min %.1f  max %.1f' % (i, min(v), max(v)))
print('C64 unit entries (stream unit, drive in) %s, odd %s' % (ENT, ODD))
if UNF:
    print('format - tracks %d, bad %s, write track latency max %.1f (limit %d)' % (len(wd.fmt), wd.wtld[:6],
          max(wd.wtlat) if wd.wtlat else 0, LIM))
    if wd.wtld or not wd.fmt: ok = False
print('RESULT', 'OK' if ok and not wd.lds and not wd.early else 'FAIL')
