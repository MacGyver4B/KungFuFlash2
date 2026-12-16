#!/usr/bin/env python3
"""Compare the sectors of a G64 (decoded, header and data block with checksum) with a
D64 - also 40 tracks (c1541 only creates D64 images with 35 tracks).

  python3 -I g64compare.py <target.g64> <source.d64> [tracks]

tracks - 35 or 40 (default: from the size of the D64). Output: number of missing or
different sectors per track; exit code 0 = all equal.
"""
import struct
import sys

GCR = [0x0a, 0x0b, 0x12, 0x13, 0x0e, 0x0f, 0x16, 0x17, 0x09, 0x19, 0x1a, 0x1b, 0x0d, 0x1d, 0x1e, 0x15]
DEC = {v: i for i, v in enumerate(GCR)}


def spt(t):
    return 21 if t <= 17 else 19 if t <= 24 else 18 if t <= 30 else 17


def track(g, t):
    off = struct.unpack("<I", g[12 + (t - 1) * 8:16 + (t - 1) * 8])[0]
    if not off:
        return b""
    ln = struct.unpack("<H", g[off:off + 2])[0]
    return g[off + 2:off + 2 + ln]


def decode(bits, pos, n):
    out = []
    for i in range(n):
        q = bits[pos + i * 10:pos + i * 10 + 10]
        if len(q) < 10:
            return None
        a, b = DEC.get(int(q[:5], 2)), DEC.get(int(q[5:], 2))
        if a is None or b is None:
            return None
        out.append(a << 4 | b)
    return out


def sectors(tr):
    bits = "".join(format(x, "08b") for x in tr)
    bits = bits + bits + bits
    n = len(tr) * 8
    res = {}
    i = 0
    hdr = None
    while i < n + 4000:                 # past the start of the track (block behind the end)
        j = bits.find("1" * 10, i)
        if j < 0 or j >= n + 4000:
            break
        k = j
        while bits[k] == "1":
            k += 1
        b0 = decode(bits, k, 1)
        if b0 == [0x08]:
            h = decode(bits, k, 6)
            hdr = h[2] if h and h[1] == h[2] ^ h[3] ^ h[4] ^ h[5] else None
        elif b0 == [0x07] and hdr is not None:
            d = decode(bits, k, 258)
            if d:
                c = 0
                for x in d[1:257]:
                    c ^= x
                if c == d[257]:
                    res[hdr] = bytes(d[1:257])
            hdr = None
        i = k + 1
    return res


def main():
    g = open(sys.argv[1], "rb").read()
    d = open(sys.argv[2], "rb").read()
    tracks = int(sys.argv[3]) if len(sys.argv) > 3 else (40 if len(d) >= 768 * 256 else 35)
    bad = 0
    off = 0
    report = []
    for t in range(1, tracks + 1):
        s = sectors(track(g, t))
        b = 0
        for n in range(spt(t)):
            if s.get(n) != d[off + n * 256:off + n * 256 + 256]:
                b += 1
        if b:
            report.append("%d:%d" % (t, b))
        bad += b
        off += spt(t) * 256
    print("G64 compare %d tracks - sectors different: %d%s" % (tracks, bad, (" (" + " ".join(report) + ")") if report else ""))
    return 1 if bad else 0


sys.exit(main())
