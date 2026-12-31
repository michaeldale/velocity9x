"""Milliseconds a frame by group, one column a view."""
import subprocess, re, sys, collections
V = [('start before', 'prof-ptr', 62000, 82000, 28.8), ('start after', 'prof-cpu', 62000, 82000, 31.2), ('shore before', 'prof-shore', 95500, 115000, 25.9), ('shore after', 'prof-cpu-shore', 98500, 118000, 29.4)]
G = [('register reads', r'read32'), ('copies to the card', r'arena_put|table_put'), ('state filter', r'eg_shadow|pm4_|eg_3d!'), ('texture handles', r'd3d_handles'), ('ring writes', r'eg_cp!'), ('constants laid out', r'ts_ps20!|vertex_table|fog_floats'), ('per-draw set-up in d3d_eg', r'd3d_eg|eg_shader'), ('the core (d3d_core, d3d_vp, d3d_ps9)', r'.')]
rows = collections.defaultdict(dict)
for name, d, a, b, fps in V:
    t = subprocess.run([sys.executable, '-I', 'funcs-sym.py', d, str(a), str(b)], capture_output=True, text=True).stdout
    n, h = map(int, re.match(r'samples (\d+) in the HAL (\d+)', t).groups())
    ms = 1000 / fps
    rows['whole frame'][name] = ms
    rows['outside the driver'][name] = ms * (n - h) / n
    left = h
    for m in re.finditer(r'%\s+(\d+)\s+(\S+)', t[t.index('\n'):]):
        c = int(m[1]); left -= c
        for g, p in G:
            if re.search(p, m[2]):
                rows[g][name] = rows[g].get(name, 0) + ms * c / n; break
    rows['driver, rest'][name] = ms * left / n
print('%-40s' % '' + ''.join('%12s' % v[0] for v in V))
for k in ['whole frame', 'outside the driver'] + [g[0] for g in G] + ['driver, rest']:
    print('%-40s' % k + ''.join('%12.1f' % rows[k].get(v[0], 0) for v in V))
