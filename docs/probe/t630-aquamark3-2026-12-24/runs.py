"""Length of the fence-wait bursts in a V9XPROF window, and CPU work between.
runs.py <map> <V9XPROF.TXT> <V9XPROF.BIN> <from ms> <to ms>
"""
import re
import struct
import sys

mp, txt, binf, t0, t1 = sys.argv[1:6]
t0, t1 = int(t0), int(t1)
base = next(int(l.split()[2], 16) for l in open(txt, errors='replace')
            if l.startswith('module') and 'V9XHAL' in l.upper())
import subprocess
pub = next((int(m.group(1), 16) for l in open(mp, errors='replace')
            for m in [re.match(r'^([0-9a-f]{8})[*+ ]\s+v9x_vi_cp_fence_passed_', l)] if m))
out = subprocess.run(['C:/WATCOM/binnt64/wdis.exe', mp.rsplit('/', 1)[0] + '/vi_cp.obj'],
                     capture_output=True, text=True, errors='replace').stdout
lab = [(int(m.group(1), 16), m.group(2)) for l in out.split('Segment: _TEXT', 1)[1].split('\nSegment: ', 1)[0].splitlines()
       for m in [re.match(r'^([0-9A-F]{4,8})\t+([A-Za-z_]\w*):$', l)] if m and not m.group(2).startswith('L$')]
off = pub - dict((n, a) for a, n in lab)['v9x_vi_cp_fence_passed_']
want = (sys.argv[6].split(',') if len(sys.argv) > 6 else ['v9x_vi_cp_fence_dword_', 'v9x_vi_cp_pending_'])
rng = [(a + off, lab[i + 1][0] + off) for i, (a, n) in enumerate(lab[:-1]) if n in want]
print('ranges', [(hex(a), hex(b)) for a, b in rng])
recs = []
data = open(binf, 'rb').read()
for i in range(len(data) // 12):
    t, eip, cs = struct.unpack_from('<III', data, i * 12)
    if t0 <= t < t1:
        a = eip - base + 0xB0400000
        recs.append((t, any(x <= a < y for x, y in rng)))
span = recs[-1][0] - recs[0][0]
print('window ms', span, 'samples', len(recs), 'waiting %.1f%%' % (100 * sum(w for _, w in recs) / len(recs)))
# A burst is waiting samples with gaps of at most 2 other samples.
bursts, start, last, gap = [], None, None, 0
for t, w in recs:
    if w:
        if start is None:
            start = t
        last, gap = t, 0
    elif start is not None:
        gap += 1
        if gap > 2:
            bursts.append((start, last))
            start = None
print('bursts', len(bursts), 'a second %.1f' % (len(bursts) * 1000 / span))
for lo, hi in ((0, 2), (2, 5), (5, 10), (10, 20), (20, 50), (50, 100), (100, 1000)):
    b = [e - s + 1 for s, e in bursts if lo <= e - s + 1 < hi]
    print('  %4d-%4d ms: %6d bursts %7d ms %5.1f%% of window' % (lo, hi, len(b), sum(b), 100 * sum(b) / span))
