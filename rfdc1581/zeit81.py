#!/usr/bin/env python3
"""zeit81.py - evaluates 1581ZEIT (fdc1581-zeit.prg): DRQ stamps of 4 revolutions of a 1581.

Each stamp is the low byte of the drive's timer A (down, 2 MHz) taken 0..10 cycles after the
DRQ (poll 11 cycles - uniform, rms 3.2). Per sector the first stamp also with the high byte.
Output (cycles of the drive):
- per sector the byte period (least squares over 512 stamps)
- short term - the byte period over 16 bytes (one read frame of RFDC1581), least squares over
  17 stamps (error of one window about 0.16 per byte, 2.5 over 16 bytes); min/max/sigma
- the residuals of the stamps from the sector's straight line minus the poll's own 3.2 rms
  = jitter of the single DRQ
zeit81.py 1581ZEIT.prg"""
import sys
import statistics as st

LEN = 5152


def fit(xs, ys):
    n = len(xs)
    mx = sum(xs) / n
    my = sum(ys) / n
    sxx = sum((x - mx) ** 2 for x in xs)
    sxy = sum((x - mx) * (y - my) for x, y in zip(xs, ys))
    b = sxy / sxx
    return b, my - b * mx


def main():
    d = open(sys.argv[1], 'rb').read()[2:]
    revs = len(d) // LEN
    per, win, res = [], [], []
    print("rev sector status  period  (cycles per byte)")
    for r in range(revs):
        blk = d[r * LEN:(r + 1) * LEN]
        for s in range(10):
            lo = blk[s * 512:(s + 1) * 512]
            hi = blk[0x1400 + 2 * s]
            lo0 = blk[0x1401 + 2 * s]
            status = blk[0x1414 + s]
            t = hi * 256 + lo0
            if lo0 > 250:          # high byte read before a borrow of the low byte
                t -= 256
            ts = [t]
            for i in range(1, 512):
                ts.append(ts[-1] - ((lo[i - 1] - lo[i]) & 255))
            up = [-x for x in ts]   # rising time
            b, a = fit(list(range(512)), up)
            per.append(b)
            res += [u - (a + b * i) for i, u in enumerate(up)]
            for i in range(0, 512 - 16):
                wb, _ = fit(list(range(17)), up[i:i + 17])
                win.append(wb)
            print("%d   %2d     $%02x    %.3f" % (r + 1, s + 1, status, b))
    print()
    print("sector period  min %.3f max %.3f mean %.3f sigma %.3f" %
          (min(per), max(per), st.mean(per), st.pstdev(per)))
    print("16-byte period min %.3f max %.3f sigma %.3f (x16 - min %.1f max %.1f)" %
          (min(win), max(win), st.pstdev(win), 16 * min(win), 16 * max(win)))
    r = st.pstdev(res)
    q = (10 / 1.0) ** 0.5
    j = max(0.0, r * r - q * q) ** 0.5
    print("residual rms %.2f, poll %.2f -> DRQ jitter rms about %.2f cycles" % (r, q, j))


main()
