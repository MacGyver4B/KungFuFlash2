#!/usr/bin/env python3
"""rsim.py - RFDC1581 read, cycle exact: 1581 drive code (rfr5.bin, two parts) and C64 receive (rfdc1581.prg
recv) on two py65 CPUs, bus lines, CIA FLAG, a WD1772 model with a drifting data rate.
Checks - data and headers per side, Lost Data (47 cycles), the distance of every C64 sample of
DATA/CLK to the nearest line change (drive cycles).
rsim.py BUILD SIDES [seed] [pmin pmax] - BUILD with rfr5.bin (NSIDE >= SIDES), rfdc1581.prg/.lab
(build.sh output), py65. Env - PPM C64 clock off, IMG D81 as disk data, CWAIT C64 time per side
(C64 cycles), CSTART C64 start, ERRP CRC error rate."""
import sys, random, bisect
from py65.devices.mpu6502 import MPU

B = sys.argv[1]; SIDES = int(sys.argv[2]); SEED = int(sys.argv[3]) if len(sys.argv) > 3 else 1
PMIN = float(sys.argv[4]) if len(sys.argv) > 4 else 63.3
PMAX = float(sys.argv[5]) if len(sys.argv) > 5 else 64.3
rnd = random.Random(SEED)
import os
R = 2e6 / (985248.0 * (1 + float(os.environ.get('PPM', 0)) * 1e-6))   # drive cycles per C64 cycle (PAL; PPM - C64 clock off)
REV = 400000
LIM = 47

def labels(f):
    return {l.split(',')[0].strip(): int(l.split(',')[1], 16) for l in open(f) if l.strip()}
dl = labels(B + '/rfr5.lab'); cl = labels(B + '/rfdc1581.lab')

# ---------------- bus
class Bus:
    def __init__(s):
        s.drv = 0                       # PB value of the drive (bits 1 DATA, 3 CLK - 1 = low)
        s.c64 = 0x07                    # PA2 value of the C64 (bit 4 CLK out, bit 5 DATA out)
        s.hist = [(0.0, 1, 1)]          # (time, DATA, CLK) - 1 = high
        s.flag_t = None
    def lines(s):
        d = 0 if (s.drv & 2) or (s.c64 & 0x20) else 1
        c = 0 if (s.drv & 8) or (s.c64 & 0x10) else 1
        return d, c
    def upd(s, t):
        d, c = s.lines()
        if (d, c) != s.hist[-1][1:]:
            assert t >= s.hist[-1][0], (t, s.hist[-1])
            s.hist.append((t, d, c))
    def at(s, t):
        k = bisect.bisect_right([h[0] for h in s.hist[-64:]], t) - 1
        h = s.hist[-64:][k]
        return h[1], h[2]
bus = Bus()

# ---------------- disk / WD
IMGD = open(os.environ['IMG'], 'rb').read() if os.environ.get('IMG') else None
def sector_data(side, sec):
    if IMGD: return IMGD[side * 5120 + (sec - 1) * 512:side * 5120 + sec * 512]
    r = random.Random(side * 100 + sec + 1000 * SEED)
    if (side + sec) % 7 == 3:
        return bytes(512)
    d = bytes(r.randrange(256) for _ in range(512))
    if (side + sec) % 7 == 5:
        d = bytes(400) + d[400:]
    return d

class WD:
    def __init__(s):
        s.busy_until = 0; s.drq = []; s.data = b''; s.next = 0; s.ld = 0; s.maxlat = 0
        s.track = 0; s.sect = 1; s.status = 0; s.end = 0; s.side = 0; s.lat = []
        s.skew = 0
    def angle(s, t): return (t + s.skew) % REV
    def id_time(s, t, sec):             # next time the ID of sec passes after t
        a = (sec - 1) * 38000             # 19 ms apart (measured), index gap after 10
        base = t - s.angle(t)
        x = base + a
        while x < t + 100: x += REV
        return x
    def cmd(s, t, v):
        s.ld = 0
        if v & 0xf0 == 0x80:            # read sector
            ti = s.id_time(t, s.sect)
            t0 = ti + 2800
            # data rate - smooth (no per-byte jitter, fdc1581-zeit), period PMIN..PMAX, slowly varying
            per = rnd.uniform(PMIN, PMAX); v = rnd.uniform(-0.05, 0.05)
            s.drq = []; x = t0
            for k in range(512):
                s.drq.append(x)
                v = max(-0.05, min(0.05, v + rnd.uniform(-0.01, 0.01)))
                per += v
                if per < PMIN or per > PMAX: v = -v; per = max(PMIN, min(PMAX, per))
                x += per
            s.data = sector_data(s.side, s.sect); s.next = 0
            s.end = s.drq[-1] + 200; s.kind = 'rd'
            s.crc = 1 if rnd.random() < float(os.environ.get('ERRP', 0)) else 0
        elif v & 0xf0 == 0xc0:          # read address - next ID
            best = min(range(1, 11), key=lambda q: s.id_time(t, q))
            ti = s.id_time(t, best)
            s.drq = [ti + 64 * k for k in range(6)]
            s.data = bytes([s.track, 0, best, 2, 0, 0]); s.next = 0
            s.end = s.drq[-1] + 150; s.kind = 'id'
        else:
            s.drq = []; s.end = t + 2000; s.kind = 'x'
    def pending(s, t):                  # index of the byte with DRQ now
        while s.next < len(s.drq) and s.next + 1 < len(s.drq) and s.drq[s.next + 1] <= t:
            s.ld = 1; s.next += 1       # not read before the next one - lost
        if s.next < len(s.drq) and s.drq[s.next] <= t:
            return s.next
        return None
    def rstat(s, t):
        b = 1 if t < s.end else 0
        if s.kind == 'rd' and t >= s.end and getattr(s, 'crc', 0): b |= 8
        p = s.pending(t)
        if p is not None and t < s.end: b |= 2
        return b | (4 if s.ld else 0)
    def rdata(s, t):
        p = s.pending(t)
        if p is None:
            return s.data[min(s.next, len(s.data) - 1)] if s.data else 0
        lat = t - s.drq[p]
        if s.kind == 'rd':
            s.maxlat = max(s.maxlat, lat); s.lat.append(lat)
            if lat > LIM: s.ld = 1
            if lat > 44: LATE.append((p, round(lat, 1), dm.pc))
        s.next += 1
        return s.data[p]
wd = WD()
LATE = []

# ---------------- drive memory
class DMem:
    def __init__(s):
        s.m = bytearray(65536); s.t = 0; s.sdr_t = []; s.tb0 = 0; s.tbl = 0xffff
    def __getitem__(s, a):
        if isinstance(a, slice): return [s[i] for i in range(*a.indices(65536))]
        if a in (0x4006, 0x4007):
            v = (s.tbl - int((s.t - s.tb0) // 8)) & 0xffff
            return v & 0xff if a == 0x4006 else v >> 8
        if a == 0x6000: return wd.rstat(s.t)
        if a == 0x6003: return wd.rdata(s.t)
        if a == 0x4001:
            d, c = bus.at(s.t)
            return (s.m[a] & 0xfa) | (0 if d else 1) | (0 if c else 4)
        return s.m[a]
    def __setitem__(s, a, v):
        if a == 0x4001:
            bus.drv = v; bus.upd(s.t)
        elif a == 0x6000: wd.cmd(s.t, v)
        elif a == 0x6002: wd.sect = v
        elif a == 0x6003: wd.track = v
        elif a == 0x400c: bus.flag_t = s.t + 16          # first SRQ edge of the burst
        elif a == 0x400f:
            if v & 1: s.tb0 = s.t; s.tbl = s.m[0x4006] | s.m[0x4007] << 8
        elif a == 0x4000:
            s.m[a] = v; wd.side = drvside(); return
        s.m[a] = v
dm = DMem()
img = open(B + '/rfr5.bin', 'rb').read()
dm.m[0x300:0x1100] = img[:0xe00]
dm.m[0x1f00:0x1f00 + len(img) - 0xe00] = img[0xe00:]

# ---------------- C64 memory
class CMem:
    def __init__(s):
        s.m = bytearray(65536); s.t = 0; s.flag = 0; s.samples = []; s.sampc = set()
    def __getitem__(s, a):
        if isinstance(a, slice): return [s[i] for i in range(*a.indices(65536))]
        if a == 0xdd00:
            td = s.t * R
            d, c = bus.at(td)
            if s.pc in s.sampc: s.samples.append((td, s.pc))
            return (bus.c64 & 0x3f) | (c << 6) | (d << 7)
        if a == 0xdc0d:
            td = s.t * R
            f = bus.flag_t is not None and bus.flag_t <= td
            if f: bus.flag_t = None
            return 0x90 if f else 0
        return s.m[a]
    def __setitem__(s, a, v):
        if a == 0xdd00:
            bus.c64 = v; bus.upd(s.t * R)
        s.m[a] = v
cm = CMem()
prg = open(B + '/rfdc1581.prg', 'rb').read()
la = prg[0] | prg[1] << 8
cm.m[la:la + len(prg) - 2] = prg[2:]

def drvside():
    return dm.m[dl['side']]

# sample instructions - every lda/eor PA2 in crr4 and the continuation bit
import re
for a in range(cl['blk'], cl['blk'] + 400):
    pass
def find_pa2(lo, hi):
    out = set(); a = lo
    while a < hi:
        op = cm.m[a]
        if op in (0xad, 0x4d, 0x2c) and cm.m[a + 1] == 0x00 and cm.m[a + 2] == 0xdd:
            out.add(a)
        a += 1
    return out
cm.sampc = find_pa2(cl['blk'], cl['uwrap'])

# K patch (rdrun) - fixed bits of PA2 after the fold
k = 0x07 & 0x3f
kk = k ^ (k >> 2) ^ (k >> 4)
for n in range(4):
    cm.m[cl['kc%d' % n] + 1] = kk & 0xff

# ---------------- CPUs
D = MPU(memory=dm); D.pc = 0x300; D.sp = 0xf0
C = MPU(memory=cm); C.sp = 0xf0
STOP = 0xfff0
cm.m[STOP] = 0x4c; cm.m[STOP + 1] = STOP & 0xff; cm.m[STOP + 2] = STOP >> 8
dm.m[0x200] = 0x4c; dm.m[0x201] = 0x00; dm.m[0x202] = 0x02    # drive rts target - loop
D.sp = 0xf0; D.memory[0x1f1] = 0xff; D.memory[0x1f2] = 0x01    # return to $0200

DIO = {0x4001, 0x400c, 0x400e, 0x400f, 0x4006, 0x4007, 0x4000, 0x6000, 0x6001, 0x6002, 0x6003, 0x4003, 0x4004, 0x4005, 0x400d}
CIO = {0xdd00, 0xdc0d}
# instructions with an abs operand (and their length - 3)
def io_time(mpu, mem, ios):
    op = mem.m[mpu.pc]
    n = mpu.cycletime[op]
    if mpu.instruct[op].__name__ in ('inst_0x20', 'inst_0x4c', 'inst_0x6c'):
        return None, n
    a = mem.m[(mpu.pc + 1) & 0xffff] | mem.m[(mpu.pc + 2) & 0xffff] << 8
    # abs,x / abs,y of an i/o address (sta SDR-4,y)
    for idx in (0, mpu.x, mpu.y):
        if (a + idx) & 0xffff in ios:
            return n - 1, n
    return None, n

dt = 0.0; ct = 0.0                      # drive time (drive cycles), C64 time (C64 cycles)
def cstart():
    global ct
    C.pc = cl['recv']; C.sp = 0xf0
    C.memory[0x1f1] = (STOP - 1) & 0xff; C.memory[0x1f2] = (STOP - 1) >> 8
    cm.m[cl['side']] = side_c
side_c = 0
cstart()
ct = float(os.environ.get("CSTART", 30000))                            # the C64 starts after the drive set up (its first burst)

results = []
EMPTY = [0]
cwait = 0
fail = 0
while side_c < SIDES and dt < 5e7:
    # next key
    if C.pc == STOP and cwait == 0:
        # side received - check
        hts = bytes(cm.m[0x5500:0x552c])
        dbuf = bytes(cm.m[0x6c00:0x6c00 + 5120])
        ok = True; msgs = []
        rep = 0
        x = 0
        for b in hts[:40]: x ^= b
        for sec in range(1, 11):
            h = hts[4 * sec - 4:4 * sec]
            if h[0] != 0xa5 or h[1] != side_c or h[3] != 0x5a or h[2] & 15 != sec:
                ok = False; msgs.append('hdr%d %s' % (sec, h.hex())); continue
            want = sector_data(side_c, sec)
            if h[2] & 0x80:
                if any(want) and not h[2] & 0x70: ok = False; msgs.append('empty? %d' % sec)
                if not any(want): EMPTY[0] += 1
            else:
                if dbuf[512 * sec - 512:512 * sec] != want: ok = False; msgs.append('data %d' % sec)
                for b in dbuf[512 * sec - 512:512 * sec]: x ^= b
            if h[2] & 0x70: msgs.append('stat%d=%02x' % (sec, h[2]))
        if hts[40] != 0x3c or hts[41] != side_c or hts[43] != 0xc3 or x != hts[42]: ok = False; msgs.append('tail/sum %s %02x' % (hts[40:44].hex(), x))
        # the C64 check routine itself
        C.pc = cl['check']; C.sp = 0xf0
        C.memory[0x1f1] = (STOP - 1) & 0xff; C.memory[0x1f2] = (STOP - 1) >> 8
        n = 0
        while C.pc != STOP and n < 200000:
            C.step(); n += 1
        ck = cm.m[cl['ckerr']]
        if ck: ok = False; msgs.append('C64 check %d werr %d cks %02x' % (ck, cm.m[cl['werr']], cm.m[cl['cks']]))
        results.append((side_c, ok, rep, msgs, ct))
        print('side %d ok=%s rep=%02x %s  t=%.3f s  maxlat=%.1f' % (side_c, ok, rep, ' '.join(msgs[:4]), ct / 985248, wd.maxlat), flush=True)
        if not ok and rep & 0x80 == 0: fail += 1
        side_c += 1
        cwait = int(__import__("os").environ.get("CWAIT", 0)) or rnd.choice([3000, 15000, 40000, 90000])   # REU store etc.
        continue
    if C.pc == STOP and cwait:
        ct += cwait; cwait = 0; cstart(); continue
    di, dn = io_time(D, dm, DIO)
    ci, cn = io_time(C, cm, CIO)
    dk = dt + (di if di is not None else 0)
    ck = (ct + (ci if ci is not None else 0)) * R
    if dk <= ck:
        dm.t = dt + (di if di is not None else dn - 1); dm.pc = D.pc
        c0 = D.processorCycles; D.step(); dt += D.processorCycles - c0
    else:
        cm.t = ct + (ci if ci is not None else cn - 1); cm.pc = C.pc
        if bus.flag_t is not None and bus.flag_t < 59000 and ct < 30001: bus.flag_t = None
        c0 = C.processorCycles; C.step(); ct += C.processorCycles - c0

# sample margins
ts = [h[0] for h in bus.hist]
mg = []
for t, pc in cm.samples:
    k = bisect.bisect_right(ts, t)
    before = t - ts[k - 1] if k else 1e9
    after = ts[k] - t if k < len(ts) else 1e9
    mg.append(min(before, after))
mg.sort()
print('sides %d, failed %d, samples %d, closest to a line change %s drive cycles' % (len(results), fail, len(mg), ['%.1f' % x for x in mg[:8]]))
print('WD max latency %.1f (limit %d), lat > 40 - %d' % (wd.maxlat, LIM, sum(1 for l in wd.lat if l > 40)))
print('time %.3f s for %d sides, empty sectors skipped %d' % (ct / 985248, side_c, EMPTY[0]))

inv = sorted((v, k) for k, v in dl.items() if 0x300 <= v < 0x2000 and k not in ('ENC','end','end2'))
def dnear(a):
    i = bisect.bisect_right([x[0] for x in inv], a) - 1
    return '%s+%d' % (inv[i][1], a - inv[i][0])
import collections
print('late', collections.Counter(dnear(pc) for p, l, pc in LATE).most_common(8), LATE[:6])
