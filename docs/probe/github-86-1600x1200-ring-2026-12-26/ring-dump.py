"""List the fences and copy rows in a V9XVIDMA.TXT ring dump."""
import sys

lines = open(sys.argv[1]).read().splitlines()
ring = [int(l, 16) for l in lines[lines.index('[Ring]') + 1:] if l.strip()]
print('ring dwords', len(ring))
i = 0
rows = []
fences = []
bad = 0
while i < len(ring):
    op = ring[i] & 0xff
    if op == 1:
        rows.append((i, ring[i + 1], ring[i + 3], ring[i + 5]))
        i += 7
    elif op == 5:
        fences.append((i, ring[i + 3]))
        i += 4
    elif op == 11:
        i += 5
    elif op == 0:
        i += 1
    else:
        bad += 1
        i += 1
print('copies', len(rows), 'fences', len(fences), 'unknown', bad)
print('first/last fence', [(hex(a), hex(b)) for a, b in (fences[0], fences[-1])])
print('fence positions step', sorted({b[0] - a[0] for a, b in zip(fences, fences[1:])}),
      'sequence step', sorted({b[1] - a[1] for a, b in zip(fences, fences[1:])}))
print('first rows', [tuple(map(hex, r)) for r in rows[:2]], 'last', tuple(map(hex, rows[-1])))
print('row bytes', {r[1] for r in rows}, 'dest step', {b[3] - a[3] for a, b in zip(rows, rows[1:])})
