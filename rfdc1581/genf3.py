#!/usr/bin/env python3
"""RFDC1581 read way 2 - frame routines (frm.inc).
frm: one frame = 16 WD bytes read + 8 bytes sent. Entered by a branch right after a DRQ was
seen (the DRQ 5..13 cycles before t = 0; rfr3.a65 pushes the return address). The WD1772 must
have each byte read within 23.5 us (47 cycles) of its DRQ - with the windows below and P =
63.8..64.3 cycles per byte the latest read (byte 9) is 45 cycles after its DRQ. fsn: 8 bytes sent, no reads (free running, between sectors and after the
side was read).
Ring buffer $1000-$1FFF (pages and with $0f, or $10). Reads: ldy #j / lda WDD / sta (rp),y for
j < 15, byte 15 to tmp15 (written by the next frame to (rpo),y). rp += 16 in the frame.
Send: X = byte (pairs lda Tk,x / sta PB), fetch ldx $xxxx patched from snl/snh + j. The frame
counts (C64 was ready at t = 0, rdy bit 2): snl += 8, nsent += 1, sum = checksum of the 8 bytes
(xor) - all without branches.
genf3.py DS TL"""
import sys, re
DS = int(sys.argv[1]); TL = int(sys.argv[2])
SYS = sys.argv[3] if len(sys.argv) > 3 else "pal"
R = 2e6 / (985248 if SYS == "pal" else 1022727)
P = 8
PAIR = [0, 12, 24, 36]
c64t = [49 * j + PAIR[k] for j in range(P) for k in range(4)]
HOLD = 26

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
    put(k0, [('lda PB', 4), ('sta rdy', 3), ('and #4', 2), ('tay', 2), ('lda #$51', 2), ('sta CRA', 4), ('lda #$ff', 2),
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
        pieces.append(('A%d' % j, [('lda snl', 3), ('ora #%d' % j, 2), ('#AL%d' % j, 4), ('lda snh', 3), ('#AH%d' % j, 4)],
                       0, hi - 16, [], None))
        pieces.append(('F%d' % j, [('#F%d' % j, 4)], lo, hi, ['A%d' % j], None))
        nxt = pstart['P%d' % (4 * j + 4)] - 4 if j + 1 < P else 2000
        pieces.append(('C%d' % j, [('txa', 2), ('eor sumn', 3), ('sta sumn', 3)],
                       lo, nxt, ['F%d' % j, 'S'], None))
    after_a = ['A%d' % j for j in range(P)]
    after_c = ['C%d' % j for j in range(P)]
    pieces.append(('M1', [('lda rdy', 3), ('and #4', 2), ('cmp #4', 2), ('lda #0', 2), ('sbc #0', 2), ('sta msk', 3)],
                   0, 2000, [], None))
    pieces.append(('M2', [('lda sumn', 3), ('eor sum', 3), ('and msk', 3), ('eor sumn', 3), ('sta sum', 3)],
                   0, 2000, after_c + ['M1'], None))
    pieces.append(('V1', [('lda rdy', 3), ('and #4', 2), ('asl', 2), ('clc', 2), ('adc snl', 3), ('sta snl', 3)],
                   0, 2000, after_a, None))
    pieces.append(('V2', [('lda snh', 3), ('adc #0', 2), ('and #$0f', 2), ('ora #$10', 2), ('sta snh', 3)],
                   0, 2000, ['V1'], 'V1'))
    pieces.append(('N1', [('lda rdy', 3), ('and #4', 2), ('lsr', 2), ('lsr', 2), ('adc nsl', 3), ('sta nsl', 3)],
                   0, 2000, [], None))
    pieces.append(('N2', [('lda nsh', 3), ('adc #0', 2), ('sta nsh', 3)], 0, 2000, ['N1'], 'N1'))
    if reads:
        pieces.append(('W', [('ldy #15', 2), ('lda tmp15', 3), ('sta (rpo),y', 6)], 0, 900, [], None))
        for j in range(1, 15):
            d = int(0.015 * 64 * j + 0.999)
            lo, hi = 64 * j - 5 + d, 64 * j + 40 - d
            pieces.append(('R%d' % j, [('ldy #%d' % j, 2), ('lda WDD', 4), ('sta (rp),y', 6)], lo - 5, hi - 5, [], None))
        pieces.append(('U1', [('lda rp', 3), ('sta rpo', 3), ('clc', 2), ('adc #16', 2), ('sta rp', 3)],
                       0, 2000, ['R%d' % j for j in range(1, 15)] + ['W'], None))
        pieces.append(('U2', [('lda rp+1', 3), ('sta rpo+1', 3), ('adc #0', 2), ('and #$0f', 2), ('ora #$10', 2), ('sta rp+1', 3)],
                       0, 2000, ['U1'], 'U1'))
        d = 15
        pieces.append(('R15', [('lda WDD', 4), ('sta tmp15', 3)], 64 * 15 - 5 + d - 3, 64 * 15 + 40 - d - 3,
                       ['U2', 'M2', 'V2', 'N2', 'W'], None))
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
    out.append('        rts                   ; %4d' % t)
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
o2, t2 = tryb('fsn', False)
txt = '\n'.join(o1 + o2)
dl = []
for nm, tail in (('dlo', ['        bit $00']), ('dle', [])):
    used = [int(x) for x in re.findall(r'jsr %s(\d+)' % nm, txt)]
    if not used: continue
    for m in range(max(used), -1, -1):
        dl.append('%s%d' % (nm, m))
        if m: dl.append('        nop')
    dl += tail + ['        rts']
open('frm.inc', 'w').write(txt + '\n' + '\n'.join(dl) + '\n')
print('DS=%d TL=%d  frm %d  fsn %d cycles' % (DS, TL, t1, t2))
