import subprocess, sys, re, collections

# Groups hal_syms.py's per-function counts into causes, per window.
#   prof_cat.py <map> <objdir> <BIN> <from> <to> ...(more from/to pairs)
mp, objdir, binf = sys.argv[1:4]
pairs = sys.argv[4:]
import os
here = os.path.dirname(os.path.abspath(sys.argv[0]))

CATS = [
    ('per-vertex walk (DP2 walker, index range, depth check)',
     r'd3d_dp2!|d3d_vp!v9x_vp_fetch|ps9_corner|r3d_clip!|ps9_fetch_|dp2_compact'),
    ('per-vertex convert (wide vertex, CPU path)',
     r'd3d_ps!|d3d_ps9!|ps_triangle|ps9_cache|ps9_triangle'),
    ('vertex and shader copies into the arena',
     r'arena_copy|arena_bytes|arena_reuse|reuse_matches'),
    ('per-draw state, PM4, constants, submission',
     r'vi_3d!|vi_cp!|vi_ps20!|vi_ps11!|d3d_vi_map!|ps9_prepare|draw_shader9|vsfetch|records_put|r3d_records|d3d_vi!|d3d_core!|handle'),
    ('display flip and scanout waits', r'eg_scanout!|scanout|flip'),
    ('runtime (D3D9, its generated code)', r'^D3D9$|^unknown$'),
    ('application (3DMARK03, MSVCR, WINMM)', r'^app$'),
    ('KERNEL32', r'^KERNEL32'),
]

for i in range(0, len(pairs), 2):
    out = subprocess.run([sys.executable, '-I', here + '/hal_syms.py', mp,
                          objdir, binf, pairs[i], pairs[i + 1], 'B0400000', '100000'],
                         capture_output=True, text=True).stdout
    lines = out.splitlines()
    total = int(lines[0].split()[1])
    sums = collections.Counter()
    for line in lines[1:]:
        m = re.match(r'\s*(\d+)\s+[\d.]+%\s+(.*)$', line)
        if not m:
            continue
        n, name = int(m.group(1)), m.group(2)
        if name == 'other':
            name = 'app'
        for label, pat in CATS:
            if re.search(pat, name):
                sums[label] += n
                break
        else:
            sums['uncategorised HAL'] += n
    print('=== %s-%s ms, %d samples' % (pairs[i], pairs[i + 1], total))
    for label, n in sums.most_common():
        print('  %5.1f%%  %s' % (100.0 * n / total, label))
