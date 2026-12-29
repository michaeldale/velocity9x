"""Read a V9XDRAW<n>.BIN (d3d_core.c v9x_d3d_frame_grab_draws): the DDI 8/9
draws of the frame a grab shows, one line each.

    python -I tools/diag/drawlog.py V9XDRAW0.BIN [--zmin Z] [--zmax Z]
                                    [--stages]

With --zmin/--zmax only draws whose depth range meets [zmin, zmax] are
printed. Depth is the transformed vertex's z (0 near, 1 far); a D24 cell
holds it as z x FFFFFFh, so FD79xx is about 0.9901. --stages adds a line a
draw: each stage's colour op(arguments) and alpha op(arguments), the
texture factor, the first vertex's two words after its position and the
two textures (drivers from 2026-12-29 on).
"""
import struct
import sys

PATHS = {0: 'ff', 1: 'ps1', 2: 'ps2'}

# D3DRENDERSTATETYPE names for the states the depth question reads.
STATES = {7: 'ZENABLE', 8: 'FILLMODE', 9: 'SHADEMODE', 14: 'ZWRITEENABLE',
          15: 'ALPHATESTENABLE', 19: 'SRCBLEND', 20: 'DESTBLEND',
          22: 'CULLMODE', 23: 'ZFUNC', 24: 'ALPHAREF', 25: 'ALPHAFUNC',
          27: 'ALPHABLENDENABLE', 28: 'FOGENABLE', 34: 'FOGCOLOR',
          35: 'FOGTABLEMODE', 36: 'FOGSTART', 37: 'FOGEND',
          47: 'ZBIAS', 52: 'STENCILENABLE', 136: 'CLIPPING',
          137: 'LIGHTING', 140: 'FOGVERTEXMODE', 168: 'COLORWRITEENABLE',
          174: 'SCISSORTESTENABLE', 175: 'SLOPESCALEDEPTHBIAS',
          195: 'DEPTHBIAS'}


def f(bits):
    return struct.unpack('<f', struct.pack('<I', bits))[0]


OPS = {0: '-', 1: 'off', 2: 'arg1', 3: 'arg2', 4: 'mul', 5: 'mul2x',
       6: 'mul4x', 7: 'add', 8: 'addsigned', 9: 'addsigned2x',
       10: 'sub', 11: 'addsmooth', 12: 'blenddiffuse', 13: 'blendtexture',
       14: 'blendfactor', 15: 'blendtexturepm', 16: 'blendcurrent',
       24: 'dot3', 25: 'muladd', 26: 'lerp'}
ARGS = {0: 'dif', 1: 'cur', 2: 'tex', 3: 'fac', 4: 'spec', 5: 'temp'}


def four(word):
    return [(word >> s) & 0xff for s in (0, 8, 16, 24)]


def argument(arg):
    return (ARGS.get(arg & 0xf, '?') + ('~' if arg & 0x10 else '') +
            ('.a' if arg & 0x20 else ''))


def stages(r):
    ops = four(r[16])
    out = []
    for stage in (0, 1):
        a = [argument(x) for x in four(r[17 + stage])]
        out.append('s%d %s(%s,%s) %s(%s,%s)' % (
            stage, OPS.get(ops[2 * stage], ops[2 * stage]), a[0], a[1],
            OPS.get(ops[2 * stage + 1], ops[2 * stage + 1]), a[2], a[3]))
        if ops[2 * stage] == 1:
            break
    out.append('factor %08X vertex %08X %08X' % (r[19], r[20], r[21]))
    for t in (22, 25):
        out.append('tex %X %dx%d %08X' % (r[t], r[t + 1] & 0xffff,
                                         r[t + 1] >> 16, r[t + 2]))
    out.append('spec/fog/test %d%d%d' % (r[28] & 1, (r[28] >> 1) & 1,
                                        (r[28] >> 2) & 1))
    return '       ' + '; '.join(out)


def main():
    args = sys.argv[1:]
    with_stages = '--stages' in args
    zmin = zmax = None
    if '--zmin' in args:
        zmin = float(args[args.index('--zmin') + 1])
    if '--zmax' in args:
        zmax = float(args[args.index('--zmax') + 1])
    data = open(args[0], 'rb').read()
    magic, words, frame, seen, kept, width, height, _ = struct.unpack_from(
        '<8I', data, 0)
    print('frame %d: %d draws seen, %d kept, screen %dx%d'
          % (frame, seen, kept, width, height))
    # The vertex block (header word 7 draws of 64 x 4 words), after the
    # records: --verts N prints record N's corners in the order drawn.
    if '--verts' in args:
        n = int(args[args.index('--verts') + 1])
        if n >= _:
            print('record %d has no vertex block (%d kept)' % (n, _))
            return
        r = struct.unpack_from('<%dI' % words, data, 32 + n * words * 4)
        base = 32 + kept * words * 4 + n * 64 * 16
        for v in range(min(r[3], 64)):
            x, y, z, w = struct.unpack_from('<4f', data, base + v * 16)
            print('%3d x %10.2f y %10.2f z %.6f rhw %.6f' % (v, x, y, z, w))
        return
    print('  #  op path prim  count  read fvf      ps       ze zw zf ab '
          'src dst  z min    z max      x min   x max   y min   y max  '
          'target   depth')
    for i in range(kept):
        r = struct.unpack_from('<%dI' % words, data, 32 + i * words * 4)
        lo, hi = f(r[8]), f(r[9])
        if (r[1] & 0xff) == 0xfe:
            pairs = (r[1] >> 8) & 0xff
            print('%4d STATE %s' % (i, ' '.join(
                '%s=%X' % (STATES.get(r[2 + k * 2], str(r[2 + k * 2])),
                           r[3 + k * 2]) for k in range(pairs))))
            continue
        if (r[1] & 0xff) == 0xfc:
            route = {1: 'dp2', 2: 'callback'}.get((r[1] >> 8) & 0xff, '?')
            print('%4d TARGET via %s ddi8=%d z %d/%d -> %d/%d target %08X '
                  'depth %08X' % (i, route, r[2], r[3] & 0xff,
                                  (r[3] >> 8) & 0xff, r[6] & 0xff,
                                  (r[6] >> 8) & 0xff, r[14], r[15]))
            continue
        if (r[1] & 0xff) == 0xfd:
            if (r[1] >> 8) & 0xff == 0x20:
                print('%4d ZRANGE min %.6f max %.6f' % (i, lo, hi))
            else:
                print('%4d VIEWPORT x %d y %d w %d h %d'
                      % (i, r[2], r[3], r[4], r[5]))
            continue
        if (r[1] & 0xff) == 0xff:
            flags = (r[1] >> 8) & 0xff
            parts = [n for b, n in ((1, 'target'), (2, 'z'), (4, 'stencil'))
                     if flags & b]
            print('%4d CLEAR %s rects=%d depth=%.6f colour=%08X stencil=%d '
                  'x %.0f-%.0f y %.0f-%.0f target %08X depth %08X'
                  % (i, '+'.join(parts), r[2], lo, r[4], r[5], f(r[10]),
                     f(r[11]), f(r[12]), f(r[13]), r[14], r[15]))
            continue
        if (r[1] & 0xff) == 0xfb:
            # A draw the GPU transforms (v9x_d3d_vs9_drawlog).
            flags = (r[1] >> 8) & 0xff
            prim = (r[1] >> 16) & 0xff

            def ops(word):
                return '/'.join(str((word >> s) & 0xff) for s in (0, 8, 16))

            print('%4d %s%s %d x%-5d vs %X ps %X ops %s a %s '
                  'z %d/%d/%d ab %d %d>%d at %d fog %d '
                  'tex %X %dx%d, %X %dx%d addr %08X tf %08X target %08X %s'
                  % (i, 'VS' if flags & 1 else 'FF',
                     ' LOST' if flags & 2 else '', prim, r[2], r[3], r[5],
                     ops(r[4]), ops(r[8]),
                     r[6] & 0xff, (r[6] >> 8) & 0xff, (r[6] >> 16) & 0xff,
                     r[6] >> 24, r[7] & 0xffff, r[7] >> 16, r[30], r[31],
                     r[9], r[10] & 0xffff, r[10] >> 16,
                     r[11], r[12] & 0xffff, r[12] >> 16, r[13], r[28], r[14],
                     ' '.join('(%.2f %.2f %.2f)' % tuple(
                         f(b) for b in r[16 + 3 * c:19 + 3 * c])
                         for c in range(4))))
            continue
        if zmin is not None and hi < zmin:
            continue
        if zmax is not None and lo > zmax:
            continue
        print('%4d %02X %-4s %d %6d %5d %08X %08X %2d %2d %2d %2d %3d %3d '
              '%.6f %.6f %7.1f %7.1f %7.1f %7.1f %08X %08X'
              % (i, r[1] & 0xff, PATHS.get((r[1] >> 8) & 0xff, '?'),
                 (r[1] >> 16) & 0xff, r[2], r[3], r[4], r[5],
                 r[6] & 0xff, (r[6] >> 8) & 0xff, (r[6] >> 16) & 0xff,
                 r[6] >> 24, r[7] & 0xffff, r[7] >> 16, lo, hi,
                 f(r[10]), f(r[11]), f(r[12]), f(r[13]), r[14], r[15]))
        if with_stages:
            print(stages(r))


main()
