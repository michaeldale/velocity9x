"""detail.py <groups.py> <map> <obj> <txt> <bin>: per-function shares for the
DirectX 9 paths, and the hottest addresses in v9x_intel_hsw_fetch_copy."""
import sys, re, collections
g = sys.argv[1]; sys.argv = [g] + sys.argv[2:6] + ['30']
src = open(g).read().split("data = open(binf")[0]
exec(src)
import struct
data = open(binf, 'rb').read()
c = collections.Counter(); hot = collections.Counter(); n = 0
for t, eip, cs in struct.iter_unpack('<III', data[:len(data)//12*12]):
    n += 1
    if hal[0] <= eip < hal[0]+hal[1]:
        j = bisect.bisect_right(addrs, eip-hal[0]+0xB0400000)-1
        a, o, f = syms[j]
        c[(o, f)] += 1
        if f.startswith('v9x_intel_hsw_fetch_copy'): hot[eip-hal[0]+0xB0400000-a] += 1
p = lambda k: 100.0*k/n
print('samples', n)
print('d3d_cut            %.2f' % p(sum(v for (o,f),v in c.items() if o=='d3d_cut')), c and [(f, round(p(v),2)) for (o,f),v in c.most_common() if o=='d3d_cut'][:8])
old=[(f,round(p(v),2),v) for (o,f),v in c.most_common() if re.search(r'ps9_(corner|wide|word|cache|float|color)|draw_shader9_?$',f)]
print('old DX9 path       %.2f' % p(sum(x[2] for x in old)), [x[:2] for x in old])
new=[(f,round(p(v),2),v) for (o,f),v in c.most_common() if 'fetch' in f or o=='hsw_fetch']
print('in-place path      %.2f' % p(sum(x[2] for x in new)), [x[:2] for x in new])
print('fetch_copy hot offsets:', [('%X'%k, round(100.0*v/sum(hot.values()),1)) for k,v in hot.most_common(24)])
