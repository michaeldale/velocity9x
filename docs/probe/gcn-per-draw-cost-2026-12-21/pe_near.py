import struct, sys

data = open(sys.argv[1], 'rb').read()
pe = struct.unpack_from('<I', data, 0x3C)[0]
nsec = struct.unpack_from('<H', data, pe + 6)[0]
optsz = struct.unpack_from('<H', data, pe + 20)[0]
base = struct.unpack_from('<I', data, pe + 0x34)[0]
sec = pe + 24 + optsz
secs = []
for i in range(nsec):
    s = sec + 40 * i
    vsz, va, rsz, raw = struct.unpack_from('<IIII', data, s + 8)
    secs.append((va, max(vsz, rsz), raw))


def off(rva):
    for va, sz, raw in secs:
        if va <= rva < va + sz:
            return rva - va + raw
    raise ValueError(hex(rva))


e = off(struct.unpack_from('<I', data, pe + 0x78)[0])
obase, nf, nn, af, an, ao = struct.unpack_from('<IIIIII', data, e + 16)
af, an, ao = off(af), off(an), off(ao)
names = {}
for i in range(nn):
    o = struct.unpack_from('<H', data, ao + 2 * i)[0]
    p = off(struct.unpack_from('<I', data, an + 4 * i)[0])
    names[o] = data[p:data.index(b'\0', p)].decode()
syms = []
for i in range(nf):
    r = struct.unpack_from('<I', data, af + 4 * i)[0]
    if r:
        syms.append((base + r, names.get(i, 'ord%d' % (i + obase))))
syms.sort()
print(len(syms), hex(syms[0][0]) if syms else None, hex(base))
for t in sys.argv[2:]:
    t = int(t, 16)
    best = [s for s in syms if s[0] <= t][-1]
    print('%08X <- %s +%X' % (t, best[1], t - best[0]))
    # Bytes around the address, for a look at the instruction.
    rva = t - base
    o = off(rva)
    print('   ', data[o - 8:o + 8].hex())
