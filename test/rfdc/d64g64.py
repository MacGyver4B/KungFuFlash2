#!/usr/bin/env python3
# d64g64.py - D64 (35 tracks) -> G64 with standard headers and a chosen ID.
# Test helper: c1541 -format ... g64 does not put the ID into the headers (all $A0 $A0).
# Usage: d64g64.py source.d64 target.g64 ID   (ID = 2 characters, e.g. Q9)
import struct
import os
import sys

GCR = [0x0a, 0x0b, 0x12, 0x13, 0x0e, 0x0f, 0x16, 0x17,
       0x09, 0x19, 0x1a, 0x1b, 0x0d, 0x1d, 0x1e, 0x15]


def gcr(data):
    out = bytearray()
    for i in range(0, len(data), 4):
        bits = 0
        for b in data[i:i + 4]:
            bits = (bits << 10) | (GCR[b >> 4] << 5) | GCR[b & 15]
        out += bits.to_bytes(5, "big")
    return out


def spt(t):
    return 21 if t <= 17 else 19 if t <= 24 else 18 if t <= 30 else 17


def zone(t):
    return 3 if t <= 17 else 2 if t <= 24 else 1 if t <= 30 else 0


TLEN = {3: 7692, 2: 7142, 1: 6666, 0: 6250}       # bytes per revolution at 300 rpm


def track(d64, t, id1, id2, off):
    n = spt(t)
    raw = bytearray()
    sectors = []
    for s in range(n):
        h = bytes([0x08, s ^ t ^ id1 ^ id2, s, t, id2, id1, 0x0f, 0x0f])
        blk = d64[off + s * 256:off + (s + 1) * 256]
        c = 0
        for b in blk:
            c ^= b
        sectors.append(b"\xff" * 5 + gcr(h) + b"\x55" * 9
                       + b"\xff" * 5 + gcr(bytes([7]) + blk + bytes([c, 0, 0])))
    step = int(os.environ.get("G64ORDER", "1"))  # test - physical sector order with interleave
    if step > 1:                                    # (like a fast formatter)
        order, used, p = [], [False] * n, 0
        for _ in range(n):
            while used[p]:
                p = (p + 1) % n
            order.append(p); used[p] = True; p = (p + step) % n
        sectors = [sectors[i] for i in order]
    rest = TLEN[zone(t)] - sum(len(x) for x in sectors)
    gap, extra = divmod(rest, n)
    for i, x in enumerate(sectors):
        raw += x + b"\x55" * (gap + (1 if i < extra else 0))
    return bytes(raw)


def main():
    raw = open(sys.argv[1], "rb").read()
    nt = 40 if len(raw) >= 768 * 256 else 35          # 40 tracks (196608/197376 bytes)
    d64 = raw[:(683 if nt == 35 else 768) * 256]
    idc = sys.argv[3].upper().encode("ascii")
    id1, id2 = idc[0], idc[1]
    n = 84
    ms = 7928
    offs = [0] * n
    sp = [0] * n
    body = b""
    pos = 12 + n * 8
    off = 0
    for t in range(1, nt + 1):
        tr = track(d64, t, id1, id2, off)
        off += spt(t) * 256
        offs[(t - 1) * 2] = pos
        sp[(t - 1) * 2] = zone(t)
        body += struct.pack("<H", len(tr)) + tr + b"\0" * (ms - len(tr))
        pos += 2 + ms
    open(sys.argv[2], "wb").write(
        b"GCR-1541" + bytes([0, n]) + struct.pack("<H", ms)
        + b"".join(struct.pack("<I", x) for x in offs)
        + b"".join(struct.pack("<I", x) for x in sp) + body)


main()
