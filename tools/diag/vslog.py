"""Read V9XVSLOG.BIN (d3d_core.c v9x_d3d_vslog_draw): the first draw under
each application vertex shader while a frame grab was armed.

    python -I tools/diag/vslog.py V9XVSLOG.BIN

Prints each program's assembly, its declaration, the fog states, the
constants it names and the first vertices' bytes.
"""
import struct
import sys

OPS = {0: ('nop', 0), 1: ('mov', 2), 2: ('add', 3), 3: ('sub', 3),
       4: ('mad', 4), 5: ('mul', 3), 6: ('rcp', 2), 7: ('rsq', 2),
       8: ('dp3', 3), 9: ('dp4', 3), 10: ('min', 3), 11: ('max', 3),
       12: ('slt', 3), 13: ('sge', 3), 14: ('exp', 2), 15: ('log', 2),
       16: ('lit', 2), 17: ('dst', 3), 18: ('lrp', 4), 19: ('frc', 2),
       20: ('m4x4', 3), 21: ('m4x3', 3), 22: ('m3x4', 3), 23: ('m3x3', 3),
       24: ('m3x2', 3), 31: ('dcl', 2), 46: ('mova', 2), 78: ('expp', 2),
       79: ('logp', 2), 81: ('def', 5)}
TYPES = {0: 'r', 1: 'v', 2: 'c', 3: 'a', 5: 'oD', 6: 'oT', 7: 'i', 14: 'b'}
RAST = {0: 'oPos', 1: 'oFog', 2: 'oPts'}
USAGE = ['position', 'blendweight', 'blendindices', 'normal', 'psize',
         'texcoord', 'tangent', 'binormal', 'tessfactor', 'positiont',
         'color', 'fog', 'depth', 'sample']
FIELDS = ['fog_enable', 'fog_color', 'table_mode', 'table_start',
          'table_end', 'table_density', 'ps', 'view_w', 'view_h', 'tfactor']


def f(bits):
    return struct.unpack('<f', struct.pack('<I', bits))[0]


def reg(t):
    kind = ((t >> 28) & 7) | ((t >> 8) & 0x18)
    n = t & 0x7ff
    return RAST.get(n, 'oR%d' % n) if kind == 4 else \
        '%s%d' % (TYPES.get(kind, '?%d_' % kind), n)


def source(t):
    swz = ''.join('xyzw'[(t >> (16 + 2 * k)) & 3] for k in range(4))
    if swz == 'xyzw':
        swz = ''
    elif len(set(swz)) == 1:
        swz = swz[0]
    mod = (t >> 24) & 0xf
    name = reg(t)
    if t & 0x2000:
        name += '[a0]'
    return ('-' if mod == 1 else '' if mod == 0 else 'mod%d:' % mod) + \
        name + ('.' + swz if swz else '')


def assembly(tokens):
    used = set()
    v = tokens[0]
    print('  vs_%d_%d' % ((v >> 8) & 0xff, v & 0xff))
    at = 1
    while at < len(tokens) and tokens[at] != 0xffff:
        t = tokens[at]
        op = t & 0xffff
        if op == 0xfffe:
            at += 1 + ((t >> 16) & 0x7fff)
            continue
        name, args = OPS.get(op, ('op%d' % op, (t >> 24) & 0xf))
        raw = tokens[at + 1:at + 1 + args]
        if (v & 0xff00) >= 0x200:
            # The length is in the token, and an indexed source (bit 13)
            # is followed by its address register's own token.
            args = (t >> 24) & 0xf
            raw = tokens[at + 1:at + 1 + args]
        a = []
        k = 0
        while k < len(raw):
            a.append(raw[k])
            if (v & 0xff00) >= 0x200 and op not in (31, 81) and \
                    raw[k] & 0x2000:
                k += 1
            k += 1
        if op == 31:
            print('  dcl_%s%d %s' % (USAGE[a[0] & 0xf], (a[0] >> 16) & 0xf,
                                     reg(a[1])))
        elif op == 81:
            print('  def %s, %s' % (reg(a[0]),
                                    ', '.join('%g' % f(x) for x in a[1:])))
        elif args:
            m = (a[0] >> 16) & 0xf
            mask = '' if m == 15 else '.' + ''.join(
                'xyzw'[k] for k in range(4) if m >> k & 1)
            print('  %s%s %s%s, %s' % (name, '_sat' if a[0] >> 20 & 1 else '',
                                       reg(a[0]), mask,
                                       ', '.join(source(x) for x in a[1:])))
            for x in a[1:]:
                if ((x >> 28) & 7) == 2 and not x & 0x2000:
                    rows = {20: 4, 21: 3, 22: 4, 23: 3, 24: 2}.get(op, 1)
                    rows = rows if x is a[-1] else 1
                    used.update(range(x & 0x7ff, (x & 0x7ff) + rows))
        at += 1 + args
    return sorted(used)


def main():
    data = open(sys.argv[1], 'rb').read()
    at = 0
    while at + 160 <= len(data):
        h = struct.unpack_from('<40I', data, at)
        if h[0] != 0x474f4c56:
            print('bad magic at', at)
            return
        at += 4 * h[1]
        tokens = struct.unpack_from('<%dI' % h[3], data, at)
        at += 4 * h[3]
        elements = [struct.unpack_from('<HHBBBB', data, at + 8 * k)
                    for k in range(h[4])]
        at += 8 * h[4]
        c = struct.unpack_from('<1024f', data, at)
        at += 4096 + 256 + 64
        tnl = data[at:at + h[5]]
        at += h[5]
        print('=== serial %d op %d words %s' % (h[2], h[6], list(h[7:13])))
        print('  ' + ' '.join('%s=%X' % (n, h[13 + k])
                              for k, n in enumerate(FIELDS)))
        print('  table start %g end %g density %g'
              % (f(h[16]), f(h[17]), f(h[18])))
        for e in elements:
            print('  stream %d at %d type %d method %d %s%d'
                  % (e[0], e[1], e[2], e[3], USAGE[e[4]], e[5]))
        for r in assembly(tokens):
            print('  c%d = %s' % (r, ' '.join('%.7g' % x
                                             for x in c[4 * r:4 * r + 4])))
        for s in range(2):
            off, stride, size, kept = h[28 + 4 * s:32 + 4 * s]
            raw = data[at:at + kept]
            at += kept
            print('  stream %d offset %d stride %d buffer %d' %
                  (s, off, stride, size))
            for v in range(min(3, kept // stride if stride else 0)):
                print('   ', ' '.join('%08X' % x for x in struct.unpack_from(
                    '<%dI' % (stride // 4), raw, v * stride)))
        print('  tnl', ' '.join('%X' % x for x in struct.unpack_from(
            '<%dI' % (len(tnl) // 4), tnl)[-64:]))


main()
