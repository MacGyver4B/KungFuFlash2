#!/usr/bin/env python3
"""genwr.py [pal|ntsc] - RFDC1581 write: drive frames and stream (fwr.inc, fst.inc), delays
(fdl.inc) and the C64 units that go with them (cwrp.inc / cwrn.inc, cwrs.inc the same for both).

Sync - a time mark on DATA. The C64 is ready (CLK low) and polls DATA; the drive pulls DATA low
(a unit comes) and releases it MARKD cycles later (the mark). The C64 waits for DATA high (bit PA2
/ bpl - 7 cycles), D1 cycles later it reads DATA again - high - a frame unit (cpkp / cpkn, the
branch target right after the check), low (the drive pulled it again) - a stream (cpks). Its pairs
follow at fixed times, the drive samples them at mark + MS + (c + CD) R. (Before 21.12.2026 the
drive started a unit with an SRQ burst and the C64 polled FLAG - in VICE the C64 came about 10
drive cycles later than in the simulation, so the burst time was not a reliable reference.)

Frame (fwr) - 11 WD bytes written + one unit of 4 bytes received, if the C64 is ready and the
receive limit gl allows it (rdy = PB and okt[gl] at K - DATA low only then). Entered by a branch
from one of the 8 DRQ checks (lda WDC / and #2 / bne, 8 cycles apart) - the frame starts SMIN..SMAX
= 6..14 cycles after the DRQ of its first byte. Write windows as the read frames (genrd.py) - data
rate 63.3..64.6 cycles per byte (Replica, fdc1581-zeit, slow side widened), WD1772 service time 47
cycles (datasheet, also for writing), margin 2 / 3. lda (wp),y never crosses a page (rfw.a65 - 3
plain bytes before the frames). Receive - 16 samples, each folds into the byte at once (A = PB0,
asl, eor PB1, asl x3, eor PB2, asl, eor PB3, through r0..r2 to dj; the shifts split between the
pieces as it fits), then to (rxp),y and into the xor sum (sumn - taken over by M2 only if the unit
was sent). rxp moves on by 4; at a page end the next page comes from pmh (index 2 x page + carry) -
so the units of a track run through any slots. The frames store 4 bytes at rxp even when they
take no unit - rxp must always point to a harmless place (rfw.a65, page $0B). The C64 pairs are
at least 12 C64 cycles apart (its DATA poll has 7 cycles of jitter), 17 between the bytes (iny,
lda (sp),y, tax) - the generator stretches single gaps so that the samples fall between the WD
writes (joint search of samples and WD writes) and writes the C64 unit with exactly these gaps.

Stream (fst) - units without the WD, for the verify and the rest of a track: sbst (DATA low, mark,
DATA low again = stream, release), then one unit per pass of the loop sbl as long as the drive
pulls DATA low after a unit (cv - gl not used up, and while verifying the WD still busy). The loop
follows the C64 clock with a fraction (acc, one cycle more on a carry); rxtry (rfw.a65) caps a
stream at 31 units - a C64 clock off by 100 ppm costs less than 2 cycles of margin then.

C64 tail (rfdc1581.a65 utail) - after the last pair - release the lines (+12), DATA check (+21):
low - the next unit cpks at once (constant time, the page change included, first pair at +71);
high - next byte, ready (CLK low, +40), wait for the next unit. Times in C64 cycles from the
write of the last pair.
Checked - wsim.py (both CPUs cycle exact, WD model, +-100 ppm, data rate 63.0..64.6), VICE with
-drive8mfmdrift (copy rnd.d81 / emp.d81, disk == image)."""
import sys, re, os, math, random
SYS = sys.argv[1] if len(sys.argv) > 1 else "pal"
R = 2e6 / (985248 if SYS == "pal" else 1022727)
SFX = 'p' if SYS == 'pal' else 'n'
P = 4
KR = 11
PF, PS = 63.3, 64.6
SMIN, SMAX = 6, 14
M1, M2, LIM = 2, 3, 47
GMIN = 12                                  # C64 cycles between two pair writes
GBYTE = 17                                 # ... before pair 0 of the next byte
C_CHK = 21                                 # C64 tail - DATA check (read), from the last pair
C_NEXT = 71                                # ... first pair of the next unit (continued)
C_RDY = 40                                 # ... ready (CLK low) at the latest (no page change)
JIT = 6                                    # C64 FLAG poll jitter (C64 cycles)
def win(j):
    return math.ceil(j * PS - SMIN + M1), math.floor(j * PF - SMAX + LIM - M2)
SAMP = [([('lda PB', 4), ('sta r0', 3)], 3),
        ([('lda r0', 3), ('asl', 2), ('eor PB', 4), ('asl', 2), ('asl', 2), ('asl', 2), ('sta r1', 3)], 8),
        ([('lda r1', 3), ('eor PB', 4), ('asl', 2), ('sta r2', 3)], 6)]
def s3f(j):                                # frame - byte to dj, stored later (E pieces)
    return ([('lda r2', 3), ('eor PB', 4), ('sta d%d' % j, 3)], 6)
def s3s(j):                                # stream - into sum; the last one sets DATA (cv) at once
    if j < P - 1:
        return ([('lda r2', 3), ('eor PB', 4), ('ldy #%d' % j, 2), ('sta (rxp),y', 6), ('eor sum', 3), ('sta sum', 3)], 6)
    return ([('lda r2', 3), ('eor PB', 4), ('ldx cv', 3), ('stx PB', 4), ('ldy #%d' % j, 2), ('sta (rxp),y', 6),
             ('eor sum', 3), ('sta sum', 3)], 6)
def ln(ins):
    return sum(c for _, c in ins)
V2 = [('lda rxp+1', 3), ('rol', 2), ('tax', 2), ('lda pmh,x', 4), ('sta rxp+1', 3)]

class Lay:
    """cycle layout - fixed blocks, then pieces (tag, ins, earliest, latest, deps, glue) greedily"""
    def __init__(s):
        s.occ = {}; s.items = []
    def free(s, a, n):
        o = s.occ
        if a < 0 or any(c in o for c in range(a, a + n)):
            return False
        if (a - 1) not in o and (a - 2) in o:
            return False                   # a hole of one cycle before
        if (a + n) not in o and (a + n + 1) in o:
            return False                   # ... or after
        return True
    def put(s, a, ins, tag):
        n = ln(ins)
        if not s.free(a, n):
            raise RuntimeError('put %s %d' % (tag, a))
        for c in range(a, a + n): s.occ[c] = tag
        s.items.append((a, ins, tag))
    def pieces(s, pieces, limt=1400, rnd=None):
        done = {}
        t = 0
        remaining = pieces[:]
        while remaining and t < limt:
            if t in s.occ:
                t += 1; continue
            g = t
            while g < limt + 60 and g not in s.occ: g += 1
            gap = g - t
            cand = [p for p in remaining if p[2] <= t <= p[3] and all(dd in done for dd in p[4]) and not p[5]]
            partners = {q[5]: q for q in remaining if q[5]}
            tot = lambda p: ln(p[1]) + (ln(partners[p[0]][1]) if p[0] in partners else 0)
            cand.sort(key=lambda p: (p[3], -tot(p) if rnd is None else rnd.random(), p[0]))
            placed = False
            for p in cand:
                n = ln(p[1])
                if n > gap or gap - n == 1 or ((t - 1) not in s.occ and (t - 2) in s.occ):
                    continue
                if p[0] in partners:
                    q = partners[p[0]]
                    m = ln(q[1])
                    if gap - n < m or gap - n - m == 1:
                        continue           # the partner right after it
                    s.put(t, p[1], p[0]); s.put(t + n, q[1], q[0])
                    done[p[0]] = t; done[q[0]] = t + n
                    remaining.remove(p); remaining.remove(q)
                    t += n + m; placed = True; break
                s.put(t, p[1], p[0]); done[p[0]] = t; remaining.remove(p); t += n; placed = True; break
            if not placed:
                t += 1
        if remaining:
            raise RuntimeError('not placed: %s' % [p[0] for p in remaining])
        return done
    def end(s):
        return max(a + ln(ins) for a, ins, tag in s.items)
    def emit(s, name, pre):
        out = [name] if name else []
        t = 0
        for a, ins, tag in sorted(s.items):
            n = a - t
            assert n >= 0 and n != 1, (tag, n, a, t)
            while n >= 12 and n != 13:
                if n % 2:
                    m = min((n - 15) // 2, 16)
                    if n - (15 + 2 * m) in (1, 13): m -= 1
                    out.append('        jsr %so%d' % (pre, m)); t += 15 + 2 * m; n -= 15 + 2 * m
                else:
                    m = min((n - 12) // 2, 16)
                    if n - (12 + 2 * m) in (1, 13): m -= 1
                    out.append('        jsr %se%d' % (pre, m)); t += 12 + 2 * m; n -= 12 + 2 * m
            if n % 2: out.append('        bit $00'); t += 3; n -= 3
            while n: out.append('        nop'); t += 2; n -= 2
            for txt, cy in ins:
                if txt.startswith('@'):
                    lab, txt = txt[1:].split(' ', 1)
                    out.append('%-8s%-20s; %4d %s' % (lab, txt, t, tag))
                else:
                    out.append('        %-20s; %4d %s' % (txt, t, tag))
                t += cy
        return out, t

def pad(n, pre='d'):
    """n cycles - jsr delays (12 + 2m / 15 + 2m), bit $00, nop"""
    out = []
    assert n >= 0 and n != 1, n
    while n >= 12 and n != 13:
        if n % 2:
            m = min((n - 15) // 2, 16)
            if n - (15 + 2 * m) in (1, 13): m -= 1
            out.append('        jsr %so%d' % (pre, m)); n -= 15 + 2 * m
        else:
            m = min((n - 12) // 2, 16)
            if n - (12 + 2 * m) in (1, 13): m -= 1
            out.append('        jsr %se%d' % (pre, m)); n -= 12 + 2 * m
    if n % 2: out.append('        bit $00'); n -= 3
    return out + ['        nop'] * (n // 2)

def mand(k, j, frame):
    return 9 if k == 0 else 0

SH = [0, 1, 3, 1]                          # shifts before PB1, PB2, PB3 (the fold)
def spiece(k, j, a, b, frame, stream_last=False):
    """sample k of byte j - asl x a before the eor, asl x b after (owed to the next sample);
    returns (ins, read offset)"""
    if k == 0:
        return [('lda PB', 4)] + [('asl', 2)] * b + [('sta r0', 3)], 3
    ins = [('lda r%d' % (k - 1), 3)] + [('asl', 2)] * a + [('eor PB', 4)]
    rd = 3 + 2 * a + 3
    if k < 3:
        return ins + [('asl', 2)] * b + [('sta r%d' % k, 3)], rd
    if frame:
        return ins + [('sta d%d' % j, 3)], rd
    if stream_last:
        ins += [('ldx cv', 3), ('stx PB', 4)]
    return ins + [('ldy #%d' % j, 2), ('sta (rxp),y', 6), ('eor sum', 3), ('sta sum', 3)], rd

def place_samples(L, s_of, frame, rnd, gfix=None):
    """samples at the C64 pair times - each gap as short as the C64 allows and the drive fits
    (gfix - the gaps given); the shifts split between the pieces as it fits"""
    gaps = []
    c = 0
    bprev = 0
    for i in range(4 * P):
        j, k = divmod(i, 4)
        a = SH[k] - bprev if k else 0
        bs = list(range(0, SH[(k + 1) % 4] + 1)) if k < 3 else [0]
        rnd.shuffle(bs)
        if gfix is not None:
            gl_ = [0 if i == 0 else gfix[i - 1]]
        else:
            g0 = 0 if i == 0 else GBYTE if k == 0 else GMIN
            gl_ = [0] if i == 0 else [g for g in range(g0, GMIN + 17) if g - 8 - mand(k, j, frame) != 1]
        ok = None
        for g in gl_:
            for b in bs:
                ins, rd = spiece(k, j, a, b, frame, (not frame) and i == 15)
                aa = s_of(c + g) - rd
                if L.free(aa, ln(ins)):
                    ok = (g, b, ins, aa); break
            if ok: break
        if not ok:
            raise RuntimeError('sample %d' % i)
        g, b, ins, aa = ok
        c += g
        if i: gaps.append(g)
        bprev = b
        L.put(aa, ins, 'S%d' % i)
    return gaps, c

# K - C64 ready (CLK low) and gl not used up - DATA low (the C64 waits for it, then for the time mark)
# (pbv - FS, at the end FS + 2 - DATA stays low until the DOS takes over, so the C64's CLOSE waits)
K = [('ldx gl', 3), ('lda PB', 4), ('and okt,x', 4), ('sta rdy', 3), ('and #4', 2), ('lsr', 2),
     ('ora pbv', 3), ('sta PB', 4)]
# time mark - DATA released (it was low if a unit comes). The C64 polls DATA high (bit PA2 / bpl,
# 7 cycles) - its read r lies RISE + 0 .. 7R after the release write; its first pair (frame unit)
# at r + 17 + D1 + CD C64 cycles (bpl 2, D1, bit PA2 type 4, bmi 3, fill CD, lda / sta - the
# frame unit is the branch target right after the type check).
# The sample in the middle of the 12 cycle window of the pair - mark + MS + (c + CD) R.
RISE = 1                                   # drive cycles until the C64 sees the line high
D1 = 5                                     # C64 delay between the mark and the type check (type window >= 6)
MS = RISE + 3.5 * R + (17 + D1 + 6) * R
MARKD = 18                                 # mark after the DATA low write - the C64 polls 7 cycles (14.2)

def joint(L, s_of, rnd, budget=4000):
    """samples and WD writes together - depth first over the samples (gap, shift split); after
    each sample the WD writes whose window ends before it are placed (earliest free spot). The
    first solution with the smallest stretch found in the budget."""
    wins = {j: win(j) for j in range(1, KR)}
    best = [None]
    cnt = [0]
    def wfit(L, upto, placed):
        """place the WD writes whose latest start is below upto - False if one does not fit"""
        for j in range(1, KR):
            if j in placed: continue
            lo, hi = wins[j]
            if hi - 11 >= upto: continue
            for a in range(lo - 10, hi - 11 + 1):
                if L.free(a, 11):
                    L.put(a, [('ldy #%d' % j, 2), ('lda (wp),y', 5), ('sta WDD', 4)], 'W%d' % j)
                    placed.add(j)
                    break
            else:
                return False
        return True
    def rec(i, c, bprev, gaps, L, placed):
        cnt[0] += 1
        if cnt[0] > budget: return
        if best[0] is not None and c >= best[0][0]: return
        if i == 4 * P:
            L2 = Lay(); L2.occ = dict(L.occ); L2.items = list(L.items)
            p2 = set(placed)
            if not wfit(L2, 10 ** 6, p2): return
            best[0] = (c, list(gaps), L2)
            return
        j, k = divmod(i, 4)
        a = SH[k] - bprev if k else 0
        bs = list(range(0, SH[(k + 1) % 4] + 1)) if k < 3 else [0]
        g0 = 0 if i == 0 else GBYTE if k == 0 else GMIN
        gl_ = [0] if i == 0 else [g for g in range(g0, g0 + 14) if g - 8 - mand(k, j, True) != 1]
        for g in gl_:
            for b in bs:
                ins, rd = spiece(k, j, a, b, True)
                aa = s_of(c + g) - rd
                if not L.free(aa, ln(ins)): continue
                L2 = Lay(); L2.occ = dict(L.occ); L2.items = list(L.items)
                L2.put(aa, ins, 'S%d' % i)
                p2 = set(placed)
                if not wfit(L2, aa, p2): continue
                rec(i + 1, c + g, b, gaps + ([g] if i else []), L2, p2)
    rec(0, 0, 0, [], L, set())
    if best[0] is None:
        raise RuntimeError('no joint placement')
    return best[0]

def frame(seed, CD):
    rnd = random.Random(seed)
    L = Lay()
    L.put(0, [('ldy #0', 2), ('lda (wp),y', 5), ('sta WDD', 4)], 'W0')   # write at 10 (11)
    L.put(11, K, 'K')
    tlow = 11 + ln(K) - 1                  # DATA low write
    tmark = tlow + MARKD
    L.put(tmark - 6, [('lda pbv', 3), ('sta PB', 4)], 'MK')
    s_of = lambda c: round(tmark + MS + (c + CD) * R)
    c15, gaps, L = joint(L, s_of, rnd)
    # the C64 is ready again (CLK low) before the next frame reads PB - earliest next frame start
    # 11 * PF + SMIN - SMAX, its K reads PB at +17; the C64 time of a pair write is the sample less
    # 9R (the middle of its window), the jitter up to JIT later
    rdy = tmark + MS + (c15 + C_RDY + CD - 6 + JIT / 2) * R
    if rdy > 11 * PF + SMIN - SMAX + 17 - 4:
        raise RuntimeError('C64 ready too late %d' % rdy)
    pend = {tag: a + ln(ins) for a, ins, tag in L.items}
    pst = {tag: a for a, ins, tag in L.items}
    pieces = [('SM', [('lda sum', 3), ('sta sumn', 3)], 0, 2000, [], None)]
    for j in range(P):
        pieces.append(('E%d' % j, [('lda d%d' % j, 3), ('ldy #%d' % j, 2), ('sta (rxp),y', 6), ('eor sumn', 3),
                                   ('sta sumn', 3)], pend['S%d' % (4 * j + 3)], 2000,
                       ['SM'] + (['E%d' % (j - 1)] if j else []), None))
    pieces += [
              ('M1', [('lda rdy', 3), ('and #4', 2), ('cmp #4', 2), ('lda #0', 2), ('sbc #0', 2), ('sta msk', 3)],
               0, 2000, [], None),
              ('GL', [('lda gl', 3), ('clc', 2), ('sbc msk', 3), ('sta gl', 3)], 0, 2000, ['M1'], None),
              ('M2', [('lda sumn', 3), ('eor sum', 3), ('and msk', 3), ('eor sumn', 3), ('sta sum', 3)],
               pend['S15'], 2000, ['M1', 'E3'], None),
              ('V1', [('lda rdy', 3), ('and #4', 2), ('clc', 2), ('adc rxp', 3), ('sta rxp', 3)],
               pend['S15'], 2000, ['E3'], None),
              ('V2', V2, 0, 2000, ['V1'], 'V1'),
              ('U1', [('lda wp', 3), ('clc', 2), ('@wadd adc #%d' % KR, 2), ('sta wp', 3)],
               pend['W%d' % (KR - 1)], 2000, [], None),
              ('U2', [('lda wp+1', 3), ('adc #0', 2), ('sta wp+1', 3)], 0, 2000, ['U1'], 'U1')]
    L.pieces(pieces, rnd=rnd if seed else None)
    end = L.end()
    first = end + 10 + 4                   # dec fcnt / beq / jmp pwc, the first check reads at +4
    # the first check not later than 7 after the earliest DRQ, the last (+56) not before the latest
    if first > 11 * PF - SMAX + 7 or first + 7 * 8 < 11 * PS - SMIN:
        raise RuntimeError('frame length %d' % end)
    out, t = L.emit('fwr', 'd')
    out += ['        dec fcnt              ; %4d' % t, '        beq fend', '        jmp pwc']
    return out, end, gaps, c15, rdy

# cv - DATA after the last sample of the next unit - low (more) if gl will not be used up (gl >= 2
# now - computed after the unit before) and, while verifying, the WD still busy
CVI = [('lda WDC', 4), ('ora nvf', 3), ('sta cvt', 3), ('lda gl', 3), ('cmp #2', 2), ('lda #0', 2),
                       ('rol', 2), ('and cvt', 3), ('asl', 2), ('ora #FS', 2), ('sta cv', 3)]
C_SE = 2                                   # stream entry - as a frame unit with CD 2 (bmi not taken 2, jmp cpks 3)

def stream():
    """fst - sbst (DATA low, mark, DATA low again = stream - the C64 starts with cpks, release),
    then the loop sbl (one unit per pass, gaps 12 / 17). sbl t = 0 at its start; samples at
    b0 + round(c * R)."""
    gB = [GBYTE if i % 4 == 0 else GMIN for i in range(1, 16)]
    cB = [0]
    for g in gB: cB.append(cB[-1] + g)
    PER = cB[-1] + C_NEXT                                # C64 cycles from unit to unit
    chk = lambda s15: s15 + (C_CHK - 9 + JIT) * R        # latest C64 DATA check (drive time)
    LEN = math.floor(PER * R)                            # loop length (+1 on a carry of acc)
    FR = round((PER * R - LEN) * 256)
    tail = 3 + 2 + 2 + 3 + 3 + 3 + 2 + 2 + 3 + 2 + 3     # lda cv .. bcs (2) / jmp sbl
    # entry - t = 0 at sbst; lda #FS+2 / sta PB (write 5); lda #acc0 / sta acc, cv; mark (release)
    # at tm; DATA low again (type stream) - after the latest mark read (RISE + 7R) and before the
    # earliest type read (RISE + (6 + D1) R); release after the latest type read (RISE + 7R +
    # (6 + D1) R) and before the first sample
    out = ['sbst    lda #FS+$02             ;    0 DATA low - a unit comes',
           '        sta PB']
    t = 6
    hd = []
    hd.append('        lda #%d                 ; fraction of the first pass' % 0)   # patched below
    hd.append('        sta acc')
    t += 5
    hd += ['        %-20s;   cv for the first unit' % x for x, c in CVI]
    t += ln(CVI)
    tm = max(5 + MARKD, t + 5)                           # mark write
    lo2 = (tm + RISE + 7 * R + 3, tm + RISE + (6 + D1) * R - 3)
    tl = math.ceil(lo2[0])                               # second low write
    if tl > lo2[1]:
        raise RuntimeError('entry type window')
    first = tm + MS + C_SE * R                           # first sample (exact)
    rel0 = math.ceil(tm + RISE + 7 * R + (6 + D1) * R + 3)
    if rel0 > first - RISE - 4:
        raise RuntimeError('entry release window')
    seq = [(tm, 'lda #FS', 'mark'), (tl, 'lda #FS+$02', 'type - stream'), (rel0, 'lda #FS', 'release')]
    for b0 in range(3, 200):
        X0 = math.floor(first) - b0                      # sbl start in sbst time
        if X0 - 3 >= rel0 + 1 and X0 - 3 - (rel0 + 1) != 1:
            break
    else:
        raise RuntimeError('entry')
    body = hd
    for w, ins, txt in seq:
        st_ = w - 5                                      # lda (2) / sta PB - write at +5
        if st_ - t < 0 or st_ - t == 1:
            raise RuntimeError('entry pad %s' % txt)
        body += pad(st_ - t) + ['        %-24s; %4d %s (write %d)' % (ins, st_, txt, w), '        sta PB']
        t = st_ + 6
    if X0 - 3 - t < 0 or X0 - 3 - t == 1:
        raise RuntimeError('entry pad end')
    body += pad(X0 - 3 - t) + ['        jmp sbl                 ; %4d' % (X0 - 3)]
    e0 = first - math.floor(first)
    acc0 = round(e0 * 256) & 0xff
    LB = Lay()
    place_samples(LB, lambda c: b0 + round(c * R), False, random.Random(1), gB)
    pend = {t: a + ln(ins) for a, ins, t in LB.items}
    pst = {t: a for a, ins, t in LB.items}
    s15 = b0 + round(cB[15] * R)
    rel_lo, rel_hi = math.ceil(chk(s15) + 1) + 6, LEN + b0 - 6 - 4
    LB.pieces([('V1', [('lda rxp', 3), ('clc', 2), ('adc #4', 2), ('sta rxp', 3)], pend['S15'], 2000, [], None),
               ('V2', V2, 0, 2000, ['V1'], 'V1'),
               ('GD', [('dec gl', 5)], 0, 2000, [], None),
               ('CV', CVI[:-1] + [('sta cvn', 3)], pend['S15'], 2000, ['GD'], None),
               ('RL', [('lda #FS', 2), ('sta PB', 4)], rel_lo - 5, rel_hi - 5, [], None)])
    endB = LB.end()
    if endB + tail > LEN or LEN - tail - endB == 1:
        raise RuntimeError('loop too long %d %d' % (endB, LEN))
    body[0] = '        lda #%d                 ; fraction of the first pass' % acc0
    out += body
    outB, tB = LB.emit('sbl', 'd')
    outB += pad(LEN - tail - tB)
    outB += ['        lda cv', '        and #2', '        beq sexit', '        lda cvn', '        sta cv',
             '        lda acc', '        clc',
             '        adc #%d' % FR, '        sta acc', '        bcs sbn', 'sbn     jmp sbl']
    return out + outB, gB, (b0, X0, endB, LEN, FR, acc0)

def fill64(n):
    o = []
    if n < 0 or n == 1:
        raise RuntimeError('c64 fill %d' % n)
    if n % 2: o.append('        bit $fb'); n -= 3
    return o + ['        nop'] * (n // 2)

def c64unit(name, gaps, CD, frame):
    """C64 unit - (frames - CD cycles after the type check), 16 pairs with the given gaps,
    then release (+12) and jmp utail. Before pair 0 of a byte - iny, lda (sp),y, tax (the next
    byte); the rest of the burst (bit $dc0d) in byte 2 of the frame units."""
    o = [name] + (fill64(CD) if frame else [])
    for i in range(4 * P):
        j, k = divmod(i, 4)
        if i:
            g = gaps[i - 1]
            md = []
            if k == 0: md = ['        iny', '        lda (sp),y', '        tax']
            o += md + fill64(g - 8 - mand(k, j, frame))
        o += ['        lda t%d,x' % k, '        sta PA2']
    o += ['        nop', '        nop', '        nop', '        lda #REL              ; release (+12)', '        sta PA2',
          '        jmp utail', name + 'e']
    return o

if __name__ == '__main__':
    best = None
    for CD in [0] + list(range(2, 30)):
        for sd in range(0, 24):
            try:
                o, end, gaps, c15, rdy = frame(sd, CD)
                c64unit('', gaps, CD, True)
            except (RuntimeError, AssertionError):
                continue
            span = CD + sum(gaps)
            if best is None or (end, span) < (best[1], best[4]):
                best = (o, end, gaps, CD, span, rdy)
        if best and CD > best[3] + 8:
            break
    if not best:
        sys.exit('no frame')
    o, end, gaps, CD, span, rdy = best
    st, gB, info = stream()
    def dl(txt, pre):
        d = []
        for nm, tail in ((pre + 'o', ['        bit $00']), (pre + 'e', [])):
            used = [int(x) for x in re.findall(r'jsr %s(\d+)' % nm, txt)]
            if not used: continue
            for m in range(max(used), -1, -1):
                d.append('%s%d' % (nm, m))
                if m: d.append('        nop')
            d += tail + ['        rts']
        return d
    open('fwr.inc', 'w').write('\n'.join(o) + '\n')
    open('fst.inc', 'w').write('\n'.join(st) + '\n')
    open('fdl.inc', 'w').write('\n'.join(dl('\n'.join(o + st), 'd')) + '\n')   # delays of both
    open('cwr%s.inc' % SFX, 'w').write('\n'.join(c64unit('cpk' + SFX, gaps, CD, True)) + '\n')
    open('cwrs.inc', 'w').write('\n'.join(c64unit('cpks', gB, 0, False)) + '\n')
    print('%s  fwr %d cycles, CD %d, gaps %s, unit %d C64 cycles, ready %.0f; stream b0 %d, sbl at %d, '
          'loop %d of %d, FR %d, acc0 %d' % ((SYS, end, CD, gaps, span, rdy) + info))
