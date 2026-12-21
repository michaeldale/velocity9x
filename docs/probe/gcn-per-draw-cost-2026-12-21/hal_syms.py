import re, struct, subprocess, sys, collections

# Every function (statics included) in V9XHAL.DLL at its linked address:
# wdis gives each object's labels at object offsets, and a public symbol
# the map places pins the object's base. Then V9XPROF samples in a tick
# window are counted by function.
#   hal_syms.py <map> <objdir> <V9XPROF.BIN> <from ms> <to ms> [load base]
mp, objdir, binf, t0, t1 = sys.argv[1:6]
load = int(sys.argv[6], 16) if len(sys.argv) > 6 else 0xB0400000
t0, t1 = int(t0), int(t1)

publics = {}
objects = []
obj = None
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
syms = []
for o in objects:
    try:
        out = subprocess.run(['C:/WATCOM/binnt64/wdis.exe', '%s/%s.obj' % (objdir, o)],
                             capture_output=True, text=True, errors='replace').stdout
    except OSError:
        continue
    text = out.split('Segment: _TEXT', 1)
    if len(text) < 2:
        continue
    body = text[1].split('\nSegment: ', 1)[0]
    labels = []
    for line in body.splitlines():
        m = label.match(line)
        if m and not m.group(2).startswith('L$'):
            labels.append((int(m.group(1), 16), m.group(2)))
    base = None
    for off, name in labels:
        if name in publics and publics[name][1] == o:
            base = publics[name][0] - off
            break
    if base is None:
        continue
    for off, name in labels:
        syms.append((base + off, '%s!%s' % (o, name)))
syms.sort()
addrs = [s[0] for s in syms]

import bisect
data = open(binf, 'rb').read()
count = collections.Counter()
total = 0
for i in range(len(data) // 12):
    tick, eip, cs = struct.unpack_from('<III', data, i * 12)
    if not (t0 <= tick < t1):
        continue
    total += 1
    if 0xB0400000 <= eip < 0xB0946000:
        a = eip - load + 0xB0400000
        j = bisect.bisect_right(addrs, a) - 1
        count[syms[j][1] if j >= 0 else '?'] += 1
    elif 0xBFF70000 <= eip < 0xBFFE3000:
        count['KERNEL32 %04X' % ((eip - 0xBFF70000) & ~0xF)] += 1
    elif 0x00570000 <= eip < 0x0070D000:
        count['D3D9'] += 1
    else:
        count['other'] += 1
print('samples', total)
for k, v in count.most_common(40):
    print('%5d  %5.1f%%  %s' % (v, 100.0 * v / total, k))
