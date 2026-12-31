"""Samples of a V9XPROF run by exact HAL function, statics included.

usage: funcs.py <profdir> <from ms> <to ms> [function to break down by address]
Each hot object is listed with wdis; its place comes from the public symbols
of its own that the map and the listing share.
"""
import bisect, collections, glob, os, re, struct, subprocess, sys
root = 'C:/everything/velocity9x-wt/hd5450/build/farcry-demo/sym/'
prof, lo, hi = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
detail = sys.argv[4] if len(sys.argv) > 4 else None
wdis = os.environ.get('WDIS')

text = pref = None
publics = {}        # name -> (address, object)
order = []
obj = ''
for line in open(root + 'ddraw-hal/v9xhal.map', errors='replace'):
    m = re.match(r'^_TEXT\s+CODE\s+AUTO\s+([0-9a-f]{8})\s+([0-9a-f]{8})', line)
    if m:
        text, size = int(m[1], 16), int(m[2], 16)
        pref = text - 0x1000
    m = re.match(r'^Module: .*[\\/]([^\\/(]+)\.obj\(', line)
    if m:
        obj = m[1]
    m = re.match(r'^([0-9a-f]{8})[*+ ]\s+(\S+)', line)
    if m:
        publics[m[2]] = (int(m[1], 16), obj)
if text is None:
    sys.exit('no _TEXT')

base = None
flat = None
for line in open(prof + '/V9XPROF.TXT', errors='replace'):
    m = re.match(r'^module \d+ ([0-9A-F]{8}) ([0-9A-F]{8}) (.+)$', line)
    if m and m[3].strip().upper().endswith('V9XHAL.DLL'):
        base, length = int(m[1], 16), int(m[2], 16)
    m = re.match(r'^flatcs ([0-9A-F]{4})', line)
    if m:
        flat = int(m[1], 16)

starts = []         # (map address, function, object, listing offset)
for o in sorted({p[1] for p in publics.values()}):
    hits = [h for h in glob.glob(root + '**/' + o + '.obj', recursive=True) if 'ddraw-hal' in h.replace('\\', '/')]
    if not hits:
        continue
    lst = root + 'lst/' + o + '.lst'
    os.makedirs(os.path.dirname(lst), exist_ok=True)
    if not os.path.exists(lst):
        subprocess.run([wdis, '-l=' + lst, hits[0]], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if not os.path.exists(lst):
        continue
    here = {}
    pending = []
    for line in open(lst, errors='replace'):
        m = re.match(r'^([0-9A-F]{4,8})\s+(?:([A-Za-z_]\w*):)?', line)
        if m and m[2] and m[2].endswith('_') and not re.match(r'^L\$\d+$', m[2]):
            here.setdefault(m[2], int(m[1], 16))
    shift = None
    for name, off in here.items():
        if name in publics and publics[name][1] == o:
            shift = publics[name][0] - off
            break
    if shift is None:
        continue
    for name, off in here.items():
        starts.append((off + shift, name, o, off))
starts.sort()
keys = [s[0] for s in starts]
total = 0
inside = 0
count = collections.Counter()
where = collections.Counter()
data = open(prof + '/V9XPROF.BIN', 'rb').read()
for tick, eip, cs in struct.iter_unpack('<III', data[:len(data) // 12 * 12]):
    if not lo <= tick < hi:
        continue
    total += 1
    if (cs & 0xffff) != flat or not base <= eip < base + length:
        continue
    inside += 1
    a = eip - base + pref
    k = bisect.bisect_right(keys, a) - 1
    if k < 0:
        count['?'] += 1
        continue
    s = starts[k]
    count[s[2] + '!' + s[1]] += 1
    if detail and s[1] == detail:
        where[s[3] + a - s[0]] += 1
print('samples', total, 'in the HAL', inside, '%.1f%%' % (100.0 * inside / total))
for name, n in count.most_common(400):
    print('%5.1f%% %6d  %s' % (100.0 * n / total, n, name))
if detail:
    print('by listing offset:')
    for off, n in sorted(where.most_common(24)):
        print('  %06X %6d' % (off, n))
