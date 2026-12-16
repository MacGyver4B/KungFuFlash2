# Shared parts of the RFDC tests in VICE (sourced). Needs R (repository root)
# and W (work folder, the current directory).

# Build RFDC into $W/build (or use RFDC_BUILD) and the label files of the
# copier (copy.lab) and of its format part (kfmt.lab) for the key checkpoints
rfdc_build() {
    O=${RFDC_BUILD:-$W/build}
    [ -f "$O/rfdc.prg" ] || OUT="$O" STAMP=${STAMP:-261216-1200} C1541= \
        sh "$R/rfdc/build.sh" > "$W/build.log" 2>&1 || { cat "$W/build.log"; exit 1; }
    (cd "$O" && xa -l "$W/copy.lab" -o "$W/xa1.bin" copy.a65 > /dev/null 2>&1 &&
        xa -DKOPIE=1 -l "$W/kfmt.lab" -o "$W/xa2.bin" format.a65 > /dev/null 2>&1)
}

# Address of a label: adr <label> <file.lab>
adr() { awk -F', ' -v n="$1" '$1 == n { print substr($2, 3) }' "$2"; }

# Address after "jsr _waitRelease" in _menuLoop of the launcher: the menu waits
# for a key there (fixed point for keys, see test/README.md)
launcher_anchor() {
    python3 -I - "$R/launcher/build/KungFuLauncher_v2.XX" <<'PY'
import sys
lbl = {}
for line in open(sys.argv[1] + ".bin.lbl"):
    f = line.split()
    lbl[f[2]] = int(f[1], 16)
b = open(sys.argv[1] + ".bin", "rb").read()
w, i = lbl["._waitRelease"], lbl["._menuLoop"] - 0x8000
print("%04x" % (0x8000 + b.index(bytes([0x20, w & 0xff, w >> 8]), i) + 3))
PY
}

# .KFF2.cfg that starts in the launcher menu (CFG_FILE, firmware/file_types.h)
kff2_cfg() {
    python3 -I - <<'PY'
c = b"KFF2\x01" + bytes([0]) + bytes(2) + bytes(4) + bytes([0]) + bytes(6)
c += bytes(1 + 256 + 128) + b"/".ljust(512, b"\0") + bytes(128)
assert len(c) == 1044
open("cfg.bin", "wb").write(c)
PY
}

# Test disks: source.d64 (random data in all 683 sectors, valid BAM, disk
# name "RFDC SOURCE", ID "Q9", or SRC), source.g64; other.g64 (other random
# data, ID "ZZ"), same.g64 (other data, ID "Q9"), empty.g64 (only $55, no sync)
make_disks() {
    python3 -I - <<'PY'
import random, struct
random.seed(1)
spt = lambda t: 21 if t <= 17 else 19 if t <= 24 else 18 if t <= 30 else 17
d = bytearray()
for t in range(1, 36):
    for s in range(spt(t)):
        d += bytes(random.randrange(256) for _ in range(256))
o = sum(spt(t) for t in range(1, 18)) * 256          # 18/0 - BAM
bam = bytearray(256); bam[0] = 18; bam[1] = 1; bam[2] = 0x41
bam[0x90:0xa0] = b"RFDC SOURCE".ljust(16, b"\xa0"); bam[0xa0:0xa2] = b"\xa0\xa0"
bam[0xa2:0xa4] = b"Q9"; bam[0xa4] = 0xa0; bam[0xa5:0xa7] = b"2A"; bam[0xa7:0xab] = b"\xa0" * 4
d[o:o + 256] = bam
open("source.d64", "wb").write(d)
n = 84; ms = 7928
offs = [0] * n; sp = [0] * n; data = b""; pos = 12 + n * 8
for t in range(1, 43):                                # 41-42 need deep clean
    z = 3 if t <= 17 else 2 if t <= 24 else 1 if t <= 30 else 0
    l = (6250, 6666, 7142, 7692)[z]
    offs[(t - 1) * 2] = pos; sp[(t - 1) * 2] = z
    data += struct.pack("<H", l) + b"\x55" * l + b"\0" * (ms - l); pos += 2 + ms
open("empty.g64", "wb").write(b"GCR-1541" + bytes([0, n]) + struct.pack("<H", ms)
    + b"".join(struct.pack("<I", x) for x in offs) + b"".join(struct.pack("<I", x) for x in sp) + data)
random.seed(2)
open("other.d64", "wb").write(bytes(random.randrange(256) for _ in range(174848)))
PY
    [ -z "${SRC:-}" ] || cp "$SRC" source.d64
    python3 -I "$T/d64g64.py" source.d64 source.g64 ${SRCID:-Q9}
    python3 -I "$T/d64g64.py" other.d64 other.g64 ZZ
    python3 -I "$T/d64g64.py" other.d64 same.g64 Q9
    # c1541 commands that copy all sectors of target.g64 (8) to target.d64 (9)
    python3 -I - > cmds <<'PY'
spt = lambda t: 21 if t <= 17 else 19 if t <= 24 else 18 if t <= 30 else 17
print("attach target.g64 8"); print("attach target.d64 9")
for t in range(1, 36):
    for s in range(spt(t)):
        print("bcopy %d %d %d %d 8 9" % (t, s, t, s))
print("quit")
PY
}

# Sectors of $1 (D64) that differ from source.d64
sectors_different() {
    python3 -I -c "
import sys
a = open('source.d64', 'rb').read(); b = open(sys.argv[1], 'rb').read()
print(sum(1 for i in range(683) if a[i*256:(i+1)*256] != b[i*256:(i+1)*256]))" "$1"
}

# target.g64 -> target.d64 with c1541
target_d64() {
    rm -f target.d64
    "$C" -format "x,xx" d64 target.d64 > /dev/null 2>&1
    sed "s/^attach target.g64 8$/attach ${1:-target.g64} 8/" cmds | "$C" > /dev/null 2>&1 || true
}
