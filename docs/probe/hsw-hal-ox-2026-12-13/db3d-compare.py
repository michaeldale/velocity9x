import sys, re, statistics
def load(p):
    d = {}
    for line in open(p, encoding='latin-1'):
        m = re.match(r'([A-Za-z0-9.]+)=([0-9.]+) (cyc/\w+)', line)
        if m: d[m.group(1)] = (float(m.group(2)), m.group(3))
    return d
a, b = load(sys.argv[1]), load(sys.argv[2])
rows = []
for k in a:
    if k in b and a[k][0] > 0:
        rows.append((k, a[k][0], b[k][0], (b[k][0] / a[k][0] - 1) * 100, a[k][1]))
cpu = [r for r in rows if not r[4].endswith('/px')]
px = [r for r in rows if r[4].endswith('/px')]
for name, grp in (('per tri/call/state rows', cpu), ('per pixel rows', px)):
    ch = [r[3] for r in grp]
    print(f'{name}: {len(grp)} rows, median change {statistics.median(ch):+.1f}%, min {min(ch):+.1f}%, max {max(ch):+.1f}%')
for r in sorted(cpu, key=lambda r: r[3])[:6] + sorted(cpu, key=lambda r: r[3])[-4:]:
    print(f'  {r[0]:34s} {r[1]:10.1f} -> {r[2]:10.1f} {r[4]:8s} {r[3]:+6.1f}%')
