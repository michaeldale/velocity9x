"""V9XPROF samples of 3DMark03 on the HD 4600, grouped by what the time is
for, whole run and per window.  groups.py <map> <objdir> <txt> <bin> <window s>
The function table is hal_syms.py's method (wdis labels pinned by a public)."""
import bisect, collections, re, struct, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

mp, objdir, txt, binf, win = sys.argv[1:6]
win = int(win) * 1000
publics, objects, obj = {}, [], None
for line in open(mp, errors='replace'):
    m = re.match(r'^Module: .*\\([^\\(]+)\.obj\(', line)
    if m:
        obj = m.group(1); objects.append(obj); continue
    m = re.match(r'^([0-9a-f]{8})[*+ ]\s+(\S+)', line)
    if m and obj:
        publics[m.group(2)] = (int(m.group(1), 16), obj)
label = re.compile(r'^([0-9A-F]{4,8})\t+([A-Za-z_][A-Za-z_0-9]*):$')

def one(o):
    out = subprocess.run(['C:/WATCOM/binnt64/wdis.exe', '%s/%s.obj' % (objdir, o)],
                         capture_output=True, text=True, errors='replace').stdout
    t = out.split('Segment: _TEXT', 1)
    if len(t) < 2:
        return []
    labels = [(int(m.group(1), 16), m.group(2))
              for m in map(label.match, t[1].split('\nSegment: ', 1)[0].splitlines())
              if m and not m.group(2).startswith('L$')]
    for off, name in labels:
        if name in publics and publics[name][1] == o:
            b = publics[name][0] - off
            return [(b + a, o, n) for a, n in labels]
    return []

with ThreadPoolExecutor(8) as ex:
    syms = sorted(s for r in ex.map(one, objects) for s in r)
addrs = [s[0] for s in syms]
mods = []
for line in open(txt, errors='replace'):
    m = re.match(r'^module \d+ ([0-9A-F]{8}) ([0-9A-F]{8}) (.*)$', line.strip())
    if m:
        mods.append((int(m.group(1), 16), int(m.group(2), 16), m.group(3).split('\\')[-1].upper()))
hal = [m for m in mods if m[2] == 'V9XHAL.DLL'][0]

WAIT = re.compile(r'wait|ring_room|idle|poll|settle|drain|fence')
FLIP = re.compile(r'flip|scanout|vblank')
VERT = re.compile(r'draw_shader9?_$|vertex|vertices|corner|ps_word|ps9_word|ps_float|ps_color|'
                  r'fvf|guard|cache_find|dp2_draw|dp2_moved|dp2_number|finite|triangle|tl_|clip|cull|'
                  r'pool|list_|fan_|index|d3d_cut')

def group(eip):
    if hal[0] <= eip < hal[0] + hal[1]:
        j = bisect.bisect_right(addrs, eip - hal[0] + 0xB0400000) - 1
        o, n = syms[j][1], syms[j][2]
        if FLIP.search(o) or FLIP.search(n): return 'flip wait', o + '!' + n
        if o == 'frame_grab': return 'grabs (instrument)', o + '!' + n
        if WAIT.search(n): return 'GPU wait', o + '!' + n
        if VERT.search(n): return 'driver per-vertex', o + '!' + n
        return 'driver per-draw, rest', o + '!' + n
    for b, s, n in mods:
        if b <= eip < b + s:
            if n == 'D3D9.DLL': return 'runtime D3D9 (its vertex processing)', n
            if n == 'KERNEL32.DLL': return 'KERNEL32', n
            return 'program and CRT', n
    return 'no module (generated vertex code)', '?'

data = open(binf, 'rb').read()
tot, wins, names, cache = collections.Counter(), collections.defaultdict(collections.Counter), collections.defaultdict(collections.Counter), {}
first = struct.unpack_from('<I', data, 0)[0]
for tick, eip, cs in struct.iter_unpack('<III', data[:len(data) // 12 * 12]):
    if eip not in cache:
        cache[eip] = group(eip)
    g, n = cache[eip]
    tot[g] += 1; names[g][n] += 1; wins[(tick - first) // win][g] += 1
n = sum(tot.values())
print('samples', n)
for g, c in tot.most_common():
    print('%5.1f%%  %s' % (100.0 * c / n, g))
    if g.startswith('driver') or g.endswith('wait'):
        print('        ' + ', '.join('%s %.1f' % (a.split('!')[1].rstrip('_'), 100.0 * b / n) for a, b in names[g].most_common(22)))
order = [g for g, _ in tot.most_common()]
print('\nstart s | ' + ' | '.join(g[:14] for g in order))
for w in sorted(wins):
    s = sum(wins[w].values())
    print('%7d | ' % (w * win // 1000) + ' | '.join('%14.1f' % (100.0 * wins[w][g] / s) for g in order))
