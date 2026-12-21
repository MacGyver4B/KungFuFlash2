#!/usr/bin/env python3
"""RFDC1581 packet routine (pkt) - one routine for both revolutions.
t = 0 - first cycle of pkt (after jsr). Force load of timer A, SDR = $FF (SRQ burst), then 32
samples (pairs of the C64 every 12/12/13/12 C64 cycles, 49 per byte), A assembles a byte, stores
it with ldx bi / sta page+k,x (k = byte in packet) and folds it into px = rol(px xor byte).
Between the samples the WD bytes - ldx page,y / stx WDD / iny (X, Y), each in its DRQ window
relative to the DRQ found right before the jsr (write revolution). In the verify revolution the
stx go to a dummy address.
genp.py DS [system] -> pkt.inc, cpk.inc (C64 packet)"""
import sys
DS = int(sys.argv[1])                      # drive cycles from the SDR write to the first pair (measured base)
SYS = sys.argv[2] if len(sys.argv) > 2 else 'pal'
CD = int(sys.argv[3]) if len(sys.argv) > 3 else 0   # C64 delay before the first pair (cycles)
import math
R = 2e6 / (985248 if SYS == 'pal' else 1022727)
P = 4                                      # bytes per packet (unit)
# WD write windows (write cycle of stx WDD, t = 0 = first cycle of pkt): the DRQ of byte 0 lies
# SMIN..SMAX cycles before t = 0 (rfg.a65 wq4b - 9-cycle poll, and, beq, jsr); data rate
# PF..PS cycles per byte (Replica, fdc1581-zeit, slow side widened), WD1772 service time 47
# (datasheet, also for writing), margins M1 / M2. (Before 21.12.2026 - 64 cycles per byte and
# 8-byte packets - Lost Data while writing.)
SMIN, SMAX, PF, PS, M1, M2 = 11, 20, 63.3, 64.6, 2, 3
def wwin(k):
    return math.ceil(k * PS - SMIN + M1), math.floor(k * PF - SMAX + 47 - M2)
# after pkt (rts) the write loop needs this long up to its next write (rfg.a65 wq4b .. wq0 ..
# wsrc) - the next byte's window must still be open then
TAIL = 6 + 40 + 18 + 8
PAIR = [0, 12, 24, 36]
c64t = [7 + 48 * j + PAIR[k] for j in range(P) for k in range(4)]
CB = 2
# C64 packet
c = []
# (CD - the C64 waits that long before the first pair - rfdc1581.a65 send, jmp into a nop
# slide, PAL 21 / NTSC 31; not in cpk.inc - the C64 part is the same for both)
for j in range(P):
    if j:
        c += ['        nop', '        nop']
    c += ['        lda t0,x', '        sta PA2', '        iny', '        nop', '        lda t1,x', '        sta PA2',
          '        bit $dc0d               ; the rest of the burst' if j == CB else '        nop\n        nop',
          '        lda t2,x', '        sta PA2', '        lda t3,x', 'lp%d     ldx DBUF,y' % j, '        sta PA2']
open('cpk.inc', 'w').write('\n'.join(c) + '\n')

# ---- timeline
T0SDR = 11                                 # write cycle of sta SDR (lda/sta CRA 0..5, lda/sta SDR 6..11)
samples = [T0SDR + DS + round((t - 7 + CD) * R) for t in c64t]
occ = {}
items = []                                 # (start, [(text, cycles)], tag)
def free(a, n):
    return all(c not in occ for c in range(a, a + n))
def put(a, ins, tag):
    n = sum(x[1] for x in ins)
    assert free(a, n), (tag, a)
    for c in range(a, a + n): occ[c] = tag
    items.append((a, ins, tag))
    return a + n
put(0, [('lda #$51', 2, None), ('sta CRA', 4, None), ('lda #$ff', 2, None), ('sta SDR', 4, None)], 'K')
for i, s in enumerate(samples):
    j, k = divmod(i, 4)
    ins = [('lda PB' if k == 0 else 'eor PB', 4)]
    if k == 0: ins += [('asl', 2)]
    elif k == 1: ins += [('asl', 2)] * 3
    elif k == 2: ins += [('asl', 2)]
    else: ins += [('ldx bi', 3), ('sta $0c00+%d,x' % j, 5, 'st%d' % j),
                  ('eor px', 3), ('sta px', 3)]      # xor of the stream (order: the final unit)
    ins = [x if len(x) == 3 else (x[0], x[1], None) for x in ins]
    a = s - 3
    n = sum(x[1] for x in ins)
    if (a - 1) in occ and (a - 1) not in occ or ((a - 1) not in occ and (a - 2) in occ):
        a += 1                             # no 1-cycle gap - read one cycle later
    assert free(a, n), ('sample', i, a)
    for cc in range(a, a + n): occ[cc] = 'S%d' % i
    items.append((a, ins, 'S%d' % i))
end_s = max(a + sum(x[1] for x in ins) for a, ins, _ in items)
# WD bytes - as many as needed so that the next one's window starts after the routine ends
WD = []
k = 0
while True:
    lo, hi = wwin(k)
    if lo > end_s + 6:
        break
    placed = None
    for w in range(max(lo, 0), hi + 1):          # write cycle of stx = w; group ldx(4) stx(4) iny(2)
        a = w - 7
        if a >= 12 and free(a, 10) and not ((a - 1) not in occ and (a - 2) in occ) \
                and not ((a + 10) not in occ and (a + 11) in occ):
            placed = a; break
    if placed is None:
        # after the samples - append at the end
        a = max(end_s, 12)
        while not free(a, 10): a += 1
        if a + 7 > hi:
            sys.exit('no place for WD byte %d (window %d..%d)' % (k, lo, hi))
        placed = a
    for cc in range(placed, placed + 10): occ[cc] = 'W%d' % k
    items.append((placed, [('ldx $0c00,y', 4, 'xws%d' % k), ('stx WDD', 4, 'xwd%d' % k), ('iny', 2, None)], 'W%d' % k))
    WD.append((k, placed + 7))
    k += 1
items.sort()
end = max(a + sum(x[1] for x in ins) for a, ins, _ in items)
M = 16
out = ['pkt']
t = 0
for a, ins, tag in items:
    n = a - t
    assert n >= 0 and n != 1, (tag, n)
    # delay ladders (dlE: M nops + rts, dlO: M nops + bit $00 + rts): one jsr for 12..12+2M
    # (even) or 15..15+2M (odd) cycles - 3 bytes per pause
    while n >= 12 and n != 13:
        if n % 2 == 0:
            m = min((n - 12) // 2, M)
            if n - (12 + 2 * m) in (1, 13): m -= 1
            out.append('        jsr dle%-2d             ; %4d' % (m, t)); t += 12 + 2 * m; n -= 12 + 2 * m
        else:
            m = min((n - 15) // 2, M)
            if n - (15 + 2 * m) in (1, 13): m -= 1
            out.append('        jsr dlo%-2d             ; %4d' % (m, t)); t += 15 + 2 * m; n -= 15 + 2 * m
    if n % 2: out.append('        bit $00               ; %4d' % t); t += 3; n -= 3
    while n: out.append('        nop                   ; %4d' % t); t += 2; n -= 2
    for x in ins:
        if x[2]: out.append(x[2])
        out.append('        %-22s; %4d %s' % (x[0], t, tag)); t += x[1]
out.append('        rts                   ; %4d' % t)
nlo, nhi = wwin(len(WD))                   # the byte after the routine - the write loop
assert t + TAIL <= nhi, ('loop after pkt too late', t, TAIL, nhi)
import re as _re
for nm, tail in (('dlo', ['        bit $00']), ('dle', [])):
    used = [int(x) for x in _re.findall(r'jsr %s(\d+)' % nm, '\n'.join(out))]
    if not used: continue
    for m in range(max(used), -1, -1):
        out.append('%s%d' % (nm, m))
        if m: out.append('        nop')
    out += tail + ['        rts']
n = len(WD)
m4 = (n + 3) // 4
q = [list(range(n))[j * m4:(j + 1) * m4] for j in range(4)]
out_ws = ['wspg    jsr wsq0                ; A -> page of all source operands (wsq0..3 - a quarter each)',
 '        jsr wsq1', '        jsr wsq2']
for j in (3, 0, 1, 2):
    out_ws += ['wsq%d' % j] + ['        sta xws%d+2' % k for k in q[j]] + ['        rts']
# steps of the write loop at the half switch - the same in four steps (no jsr - fast), then the
# step saved in svs goes on (see rfg.a65 wqh)
for j in range(4):
    out_ws += ['shq%d    lda wsrc+2' % j] + ['        sta xws%d+2' % k for k in q[j]]
    out_ws += (['        lda #<shq%d' % (j + 1), '        ldx #>shq%d' % (j + 1)] if j < 3 else
               ['        lda svs', '        ldx svs+1']) + ['        jmp snx']
out += ['',
 '; ---- A -> page of the source operands of the WD writes (xws0..)',
] + out_ws + [
]
open('pkt.inc', 'w').write('\n'.join(out) + '\nNWP = %d\nPKB = %d\n' % (n, P))
print('%s DS=%d  routine %d cycles, %d WD bytes, last sample %d' % (SYS, DS, t, len(WD), samples[-1]))
print('WD writes', WD)
