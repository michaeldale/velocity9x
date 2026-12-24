"""Exact functions (statics too) for a V9XPROF run, by module and HAL symbol.
profres.py <map> <objdir> <V9XPROF.TXT> <V9XPROF.BIN> <from ms> <to ms>
"""
import bisect
import collections
import re
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

mp, objdir, txt, binf, t0, t1 = sys.argv[1:7]
t0, t1 = int(t0), int(t1)
publics, objects, obj = {}, [], None
for line in open(mp, errors='replace'):
    m = re.match(r'^Module: .*\\([^\\(]+)\.obj\(', line)
    if m:
        obj = m.group(1)
        objects.append(obj)
        continue
    m = re.match(r'^([0-9a-f]{8})[*+ ]\s+(\S+)', line)
    if m and obj:
        publics[m.group(2)] = (int(m.group(1), 16), obj)
label = re.compile(r'^([0-9A-F]{4,8})\t+([A-Za-z_][A-Za-z_0-9]*):$')


def syms_of(o):
    out = subprocess.run(['C:/WATCOM/binnt64/wdis.exe', '%s/%s.obj' % (objdir, o)],
                         capture_output=True, text=True, errors='replace').stdout
    text = out.split('Segment: _TEXT', 1)
    if len(text) < 2:
        return []
    labels = []
    for line in text[1].split('\nSegment: ', 1)[0].splitlines():
        m = label.match(line)
        if m and not m.group(2).startswith('L$'):
            labels.append((int(m.group(1), 16), m.group(2)))
    for off, name in labels:
        if name in publics and publics[name][1] == o:
            base = publics[name][0] - off
            return [(base + a, '%s!%s' % (o, n)) for a, n in labels]
    return []


with ThreadPoolExecutor(8) as ex:
    syms = sorted(s for r in ex.map(syms_of, objects) for s in r)
addrs = [s[0] for s in syms]
mods, flat = [], 0x16F
for line in open(txt, errors='replace'):
    p = line.split(None, 4)
    if p and p[0] == 'flatcs':
        flat = int(p[1], 16)
    if len(p) == 5 and p[0] == 'module':
        mods.append((int(p[2], 16), int(p[3], 16), p[4].strip().split('\\')[-1]))
bymod, byhal, bypage = (collections.Counter() for _ in range(3))
total = 0
data = open(binf, 'rb').read()
print('records', len(data) // 12, 'last tick', struct.unpack_from('<I', data, len(data) - 12)[0])
for i in range(len(data) // 12):
    tick, eip, cs = struct.unpack_from('<III', data, i * 12)
    if not t0 <= tick < t1:
        continue
    total += 1
    if (cs & 0xffff) != flat:
        bymod['16-bit %04X' % (cs & 0xffff)] += 1
        continue
    name = next((n for b, s, n in reversed(mods) if b <= eip < b + s), 'unknown')
    bymod[name] += 1
    if name.upper() == 'V9XHAL.DLL':
        base = next(b for b, s, n in mods if n.upper() == 'V9XHAL.DLL')
        j = bisect.bisect_right(addrs, eip - base + 0xB0400000) - 1
        byhal[syms[j][1] if j >= 0 else '?'] += 1
    else:
        bypage['%s+%X' % (name, eip & ~0xF)] += 1
print('samples', total)
for title, c, n in (('module', bymod, 12), ('HAL function', byhal, 28), ('other hot spots', bypage, 8)):
    print('--', title)
    for k, v in c.most_common(n):
        print('%7d %5.1f%%  %s' % (v, 100.0 * v / total, k))
