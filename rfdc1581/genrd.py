#!/usr/bin/env python3
"""genrd.py DS TL [pal|ntsc] - RFDC1581 read, the frame of rfr4.a65 (frm.inc).
A frame = 11 WD bytes read + one unit of 4 bytes sent, if the C64 is ready and the send limit
gl allows it (rdy = PB and okt[gl] at K, burst on SRQ only then; the unit counts by msk without
branches, gl -= 1). The frame ends with dec fcnt / beq fend / jmp pwc. Entered by a branch from one of the
8 DRQ checks (lda WDC / and #2 / bne, 8 cycles apart) - the frame starts SMIN..SMAX = 6..14
cycles after the DRQ. Read windows (win) from the measured data rate - the Replica 1581
(fdc1581-zeit) 63.3..64.3 cycles per byte over 11..16 bytes, the slow side widened to 64.6 -
and the WD1772 service time 47 cycles (datasheet), margin 2 / 3 cycles. The frame ends before
the DRQ of byte 11, the next one starts on it again - no drift over more than 11 bytes.
Send - the 4 bytes from (snl),y into st0..st3 (and the xor sum), pairs lda Tk,x / sta PB,
snl/snh += 4 (gl keeps the pointer out of the slot being read).
The placement is searched (seeds), every read is checked against its window here, and the
whole read was run cycle exact (rsim.py - drive and C64 code, WD model, 61.5..64.5).
Before 21.12.2026 (genf3.py) - 16 bytes and 8-byte packets per frame, windows from a wrong
assumption, Lost Data on a real 1581."""
import sys, re, os
DS = int(sys.argv[1]); TL = int(sys.argv[2])
SYS = sys.argv[3] if len(sys.argv) > 3 else "pal"
R = 2e6 / (985248 if SYS == "pal" else 1022727)
P = int(os.environ.get('PB', 4))           # bytes per packet (C64 recv - the same)
KR = int(os.environ.get('KR', 11))         # WD bytes per frame
assert P in (4, 8)
PAIR = [0, 12, 24, 36]
c64t = [49 * j + PAIR[k] for j in range(P) for k in range(4)]
HOLD = 26
import math, os
# read windows (read cycle of lda WDD, t = 0 = frame start). DRQ j lies at j*P - s, P = PF..PS
# cycles per byte (measured data rate, Replica), s = SMIN..SMAX (poll in rfr3 - DRQ0 to t = 0).
# The read must come M1 after the latest DRQ and LIM - M2 after the earliest at the latest.
PF = float(os.environ.get('PF', 63.3)); PS = float(os.environ.get('PS', 64.6))
SMIN = int(os.environ.get('SMIN', 6)); SMAX = int(os.environ.get('SMAX', 14))
M1, M2, LIM = 2, 3, 47
def win(j):
    return math.ceil(j * PS - SMIN + M1), math.floor(j * PF - SMAX + LIM - M2)

def build(name, reads, seed=0):
    import random
    rnd = random.Random(seed)
    occ = {}
    items = []
    def free(a, n):
        return a >= 0 and all(c not in occ for c in range(a, a + n))
    def put(a, ins, tag):
        n = sum(c for _, c in ins)
        assert free(a, n), (name, tag, a)
        for c in range(a, a + n): occ[c] = tag
        items.append((a, ins, tag))
    k0 = 12 if reads else 0
    if reads:
        put(0, [('ldy #0', 2), ('lda WDD', 4), ('sta (rp),y', 6)], 'R0')
    # burst only if the C64 was ready (Y = 4: SDR, Y = 0: TOD $4008, no shift) - FLAG then always means a counted packet
    put(k0, [('ldx gl', 3), ('lda PB', 4), ('and okt,x', 4), ('sta rdy', 3), ('and #4', 2), ('tay', 2), ('lda #$51', 2), ('sta CRA', 4), ('lda #$ff', 2),
             ('sta SDR-4,y', 5),
             ('lda #FS+$02', 2), ('sta PB', 4)], 'K')
    tl = k0 + TL
    pt = [tl + DS + round(t * R) for t in c64t]
    put(tl - 5, [('lda #FS', 2), ('sta PB', 4)], 'TL')
    for i, w in enumerate(pt):
        j, k = divmod(i, 4)
        put(w - 7, [('lda T%d,x' % k, 4), ('sta PB', 4)], 'P%d' % i)
    put(pt[-1] + HOLD, [('lda #FS', 2), ('sta PB', 4)], 'E')
    pend = {tag: a + sum(c for _, c in ins) for a, ins, tag in items}
    pstart = {tag: a for a, ins, tag in items}
    last = pend['E']
    pieces = []      # (tag, ins, earliest, latest, deps, glue) glue = must follow this tag directly (only pairs between)
    pieces.append(('S', [('lda sum', 3), ('sta sumn', 3)], 0, 400, [], None))
    for j in range(P):
        lo = 0 if j == 0 else pend['P%d' % (4 * j - 1)]
        hi = pstart['P%d' % (4 * j)] - 4
        pieces.append(('G%d' % j, [('ldy #%d' % j, 2), ('lda (snl),y', 5), ('sta st%d' % j, 3), ('eor sumn', 3), ('sta sumn', 3)],
                       0, hi - 16, ['S'], None))
        pieces.append(('F%d' % j, [('ldx st%d' % j, 3)], lo, hi + 1, ['G%d' % j], None))
    after_a = ['A%d' % j for j in range(P)]
    after_c = ['G%d' % j for j in range(P)]
    pieces.append(('M1', [('lda rdy', 3), ('and #4', 2), ('cmp #4', 2), ('lda #0', 2), ('sbc #0', 2), ('sta msk', 3)],
                   0, 2000, [], None))
    pieces.append(('GL', [('lda gl', 3), ('clc', 2), ('sbc msk', 3), ('sta gl', 3)], 0, 2000, ['M1'], None))   # msk = $ff - not sent; gl -= 1 - (not sent)
    pieces.append(('M2', [('lda sumn', 3), ('eor sum', 3), ('and msk', 3), ('eor sumn', 3), ('sta sum', 3)],
                   0, 2000, after_c + ['M1'], None))
    after_f = ['G%d' % j for j in range(P)]
    pieces.append(('V1', [('lda rdy', 3), ('and #4', 2), ('clc', 2), ('adc snl', 3), ('sta snl', 3)],
                   0, 2000, after_f, None))
    pieces.append(('V2', [('lda snh', 3), ('adc #0', 2), ('sta snh', 3)], 0, 2000, ['V1'], 'V1'))
    if reads:
        pieces.append(('W', [('ldy #%d' % (KR - 1), 2), ('lda tmp15', 3), ('sta (rpo),y', 6)], 0, 900, [], None))
        for j in range(1, KR - 1):
            lo, hi = win(j)
            pieces.append(('R%d' % j, [('ldy #%d' % j, 2), ('lda WDD', 4), ('sta (rp),y', 6)], lo - 5, hi - 5, [], None))
        pieces.append(('U1', [('lda rp', 3), ('sta rpo', 3), ('clc', 2), ('adc #%d' % KR, 2), ('sta rp', 3)],
                       0, 2000, ['R%d' % j for j in range(1, KR - 1)] + ['W'], None))
        pieces.append(('U2', [('lda rp+1', 3), ('sta rpo+1', 3), ('adc #0', 2), ('and #$0f', 2), ('ora #$10', 2), ('sta rp+1', 3)],
                       0, 2000, ['U1'], 'U1'))
        lo15, hi15 = win(KR - 1)
        pieces.append(('R%d' % (KR - 1), [('lda WDD', 4), ('sta tmp15', 3)], lo15 - 3, hi15 - 3,
                       ['U2', 'M2', 'V2', 'W'], None))
    done = {}
    t = 0
    remaining = pieces[:]
    lastend = None
    LIM = 1100
    while remaining and t < LIM:
        if t in occ:
            t += 1; continue
        if t >= 2 and (t - 1) not in occ and (t - 2) in occ:
            t += 1; continue                # a hole of one cycle before - not possible
        g = t
        while g < LIM + 60 and g not in occ: g += 1
        gap = g - t
        def glue_ok(p):
            if not p[5]: return True
            # only pair/fixed blocks between the glue piece and t
            a0 = done[p[5]]
            for a, ins, tag in items:
                if a0 < a < t and not (tag.startswith('P') or tag in ('TL', 'E', 'K')):
                    return False
            return True
        cand = [p for p in remaining if p[2] <= t <= p[3] and all(dd in done for dd in p[4]) and glue_ok(p)]
        cand.sort(key=lambda p: (p[3] + (rnd.randint(0, 120) if seed else 0), p[0]))
        placed = False
        partners = {q[5]: q for q in remaining if q[5]}
        for p in cand:
            if p[5]:
                continue                    # glue pieces are placed with their leader
            n = sum(c for _, c in p[1])
            if not (n <= gap and gap - n != 1):
                continue
            if p[0] in partners:
                q = partners[p[0]]
                m = sum(c for _, c in q[1])
                # partner: right after p in the same gap, or in a later gap with only fixed blocks between
                put(t, p[1], p[0])
                tt = t + n
                ok = None
                while tt < LIM:
                    if tt in occ:
                        tt += 1; continue
                    gg = tt
                    while gg < LIM + 60 and gg not in occ: gg += 1
                    if m <= gg - tt and gg - tt - m != 1 and (tt != t + n or True):
                        # hole before the partner must not be 1
                        ok = tt; break
                    tt = gg
                trail = 0
                while (t + n + trail) not in occ and t + n + trail < LIM + 60: trail += 1
                if ok is None or (ok != t + n and trail == 1):
                    items.pop()
                    for c in range(t, t + n): del occ[c]
                    continue
                put(ok, q[1], q[0]); done[p[0]] = t; done[q[0]] = ok
                remaining.remove(p); remaining.remove(q)
                t += n; placed = True; break
            put(t, p[1], p[0]); done[p[0]] = t; remaining.remove(p); t += n; placed = True; break
        if not placed:
            t += 1
    if remaining:
        raise RuntimeError('%s not placed: %s' % (name, [(p[0], p[2], p[3]) for p in remaining][:8]))
    items.sort()
    out = [name]
    t = 0
    for a, ins, tag in items:
        n = a - t
        assert n >= 0 and n != 1, (name, tag, n, a, t)
        while n >= 12 and n != 13:
            if n % 2:
                m = min((n - 15) // 2, 16)
                if n - (15 + 2 * m) in (1, 13): m -= 1
                out.append('        jsr dlo%d' % m); t += 15 + 2 * m; n -= 15 + 2 * m
            else:
                m = min((n - 12) // 2, 16)
                if n - (12 + 2 * m) in (1, 13): m -= 1
                out.append('        jsr dle%d' % m); t += 12 + 2 * m; n -= 12 + 2 * m
        if n % 2: out.append('        bit $00'); t += 3; n -= 3
        while n: out.append('        nop'); t += 2; n -= 2
        for txt, c in ins:
            if txt.startswith('#F'):
                j = int(txt[2:]); out.append('%s_f%d  ldx $1000          ; %4d %s' % (name, j, t, tag))
            elif txt.startswith('#AL'):
                j = int(txt[3:]); out.append('        sta %s_f%d+1          ; %4d %s' % (name, j, t, tag))
            elif txt.startswith('#AH'):
                j = int(txt[3:]); out.append('        sta %s_f%d+2          ; %4d %s' % (name, j, t, tag))
            else:
                out.append('        %-20s; %4d %s' % (txt, t, tag))
            t += c
    out.append('        dec fcnt              ; %4d' % t)
    out.append('        beq fend')
    out.append('        jmp pwc')
    return out, t

def tryb(name, reads):
    err = None
    for sd in range(0, 400):
        try:
            return build(name, reads, sd)
        except RuntimeError as e:
            err = e
    sys.exit(str(err))
o1, t1 = tryb('frm', True)
txt = '\n'.join(o1)
dl = []
for nm, tail in (('dlo', ['        bit $00']), ('dle', [])):
    used = [int(x) for x in re.findall(r'jsr %s(\d+)' % nm, txt)]
    if not used: continue
    for m in range(max(used), -1, -1):
        dl.append('%s%d' % (nm, m))
        if m: dl.append('        nop')
    dl += tail + ['        rts']
open('frm.inc', 'w').write(txt + '\n' + '\n'.join(dl) + '\n')
print('DS=%d TL=%d  frm %d cycles' % (DS, TL, t1))
