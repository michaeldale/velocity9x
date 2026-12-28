"""Which block of memory each block of a V9XEG3D /bcmap draw came from.

    python scripts/decode-evergreen-bcmap.py V9XEG3D-*.INI

The probe's texture memory is 16 KB of words seed + n * 9E3779B9h, so every
8 or 16 byte block decodes to 16 texels unlike any other's. Each drawn 4x4
block is compared with all of them and named by the byte offset of the one
that fits, or -1 where none does. No layout is assumed; the layout is then
checked against the rule the first runs on an HD 5450 gave (2026-12-28):
1D tiled thin, 8x8-block tiles in rows, a tile's blocks in display order,
x0 y0 x1 x2 y1 y2 for BC1 and y0 x0 x1 x2 y1 y2 for BC2 and BC3. The colour
half and index half of a block must be adjacent for a fit, and a fit says
they are. --map prints each block's offset.
"""
import configparser
import sys

STEP = 0x9E3779B9
TOLERANCE = 4       # a third of the way, however the chip rounds it


def rgb565(c):
    r, g, b = c >> 11, (c >> 5) & 63, c & 31
    return (r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2)


def colours(c0, c1, four):
    a, b = rgb565(c0), rgb565(c1)
    if four or c0 > c1:
        return [a + (255,), b + (255,),
                tuple((2 * x + y) / 3 for x, y in zip(a, b)) + (255,),
                tuple((x + 2 * y) / 3 for x, y in zip(a, b)) + (255,)]
    return [a + (255,), b + (255,),
            tuple((x + y) / 2 for x, y in zip(a, b)) + (255,), (0, 0, 0, 0)]


def decode(words, kind):
    """The 16 texels (r, g, b, a) of the block in words."""
    c = words[-2:]
    table = colours(c[0] & 0xffff, c[0] >> 16, kind != 1)
    texels = [table[(c[1] >> (2 * i)) & 3] for i in range(16)]
    if kind == 3:
        bits = words[0] | words[1] << 32
        texels = [t[:3] + (((bits >> (4 * i)) & 15) * 17,)
                  for i, t in enumerate(texels)]
    elif kind == 5:
        bits = words[0] | words[1] << 32
        a0, a1 = bits & 255, (bits >> 8) & 255
        if a0 > a1:
            ramp = [a0, a1] + [((7 - k) * a0 + k * a1) / 7
                               for k in range(1, 7)]
        else:
            ramp = [a0, a1] + [((5 - k) * a0 + k * a1) / 5
                               for k in range(1, 5)] + [0, 255]
        texels = [t[:3] + (ramp[(bits >> (16 + 3 * i)) & 7],)
                  for i, t in enumerate(texels)]
    return texels


def inside(x, y, size):
    low = (x & 1) | (y & 1) << 1 if size == 8 else (y & 1) | (x & 1) << 1
    return low | (x >> 1) << 2 | (y >> 1) << 4


def read(path):
    ini = configparser.ConfigParser(strict=False, interpolation=None)
    ini.read(path)
    run = ini['BcMap']
    value = {k: int(run[k], 16) for k in
             ('Format', 'Mode', 'NonDisp', 'Width', 'Height', 'Pitch',
              'Level', 'Last', 'Mip', 'X', 'Y', 'Seed', 'Dwords')}
    face = int(run.get('Face', 'ffffffff'), 16)
    value['Face'] = -1 if face > 5 else face
    rows = []
    for y in range(48):
        text = run['Row%d' % y]
        rows.append([int(text[i:i + 8], 16) for i in range(0, 512, 8)])
    return value, rows


def main():
    show = '--map' in sys.argv
    for path in [a for a in sys.argv[1:] if a != '--map']:
        run, rows = read(path)
        size = 8 if run['Format'] == 1 else 16
        memory = [(run['Seed'] + n * STEP) & 0xffffffff
                  for n in range(run['Dwords'])]
        blocks = [decode(memory[n:n + size // 4], run['Format'])
                  for n in range(0, len(memory), size // 4)]
        level = run['Level']
        wide = max(run['Width'] >> level, 1)
        high = max(run['Height'] >> level, 1)
        across = (min(wide, 64) + 3) // 4
        down = (min(high, 48) + 3) // 4
        found = {}
        for by in range(down):
            for bx in range(across):
                want = [(x, y) for y in range(4) for x in range(4)
                        if bx * 4 + x < wide and by * 4 + y < high]
                fits = []
                for n, block in enumerate(blocks):
                    good = True
                    for x, y in want:
                        p = rows[by * 4 + y][bx * 4 + x]
                        got = (p >> 16 & 255, p >> 8 & 255, p & 255, p >> 24)
                        if any(abs(g - w) > TOLERANCE for g, w in
                               zip(got, block[y * 4 + x])):
                            good = False
                            break
                    if good:
                        fits.append(n * size)
                found[bx, by] = fits[0] if len(fits) == 1 else \
                    -1 if not fits else -len(fits)
        print('%s: BC%d mode %d nd %d %dx%d pitch %d level %d of %d mip %x '
              'at %d,%d face %d' % (path.replace('\\', '/').split('/')[-1],
                            (run['Format'] + 1) // 2, run['Mode'],
                            run['NonDisp'], run['Width'], run['Height'],
                            run['Pitch'], level, run['Last'], run['Mip'],
                            run['X'], run['Y'], run['Face']))
        misses = sum(1 for v in found.values() if v < 0)
        print('  %d of %d blocks found' % (len(found) - misses, len(found)))
        for by in range(down if show else 0):
            print('  ' + ' '.join('%5s' % (format(found[bx, by], 'x')
                                           if found[bx, by] >= 0 else '-')
                                  for bx in range(across)))
        base = found[0, 0]
        if base < 0 or run['X'] % 4 or run['Y'] % 4:
            continue
        # The tile hypothesis, for the pitch that fits best.
        best = None
        ox, oy = run['X'] // 4, run['Y'] // 4
        for tiles in range(1, 65):
            def at(bx, by):
                return ((by // 8 * tiles + bx // 8) * 64 +
                        inside(bx % 8, by % 8, size)) * size
            start = base - at(ox, oy)
            wrong = sum(1 for (bx, by), v in found.items()
                        if v != start + at(ox + bx, oy + by))
            if best is None or wrong < best[0]:
                best = (wrong, tiles, start)
        print('  1D thin, display: %d wrong at %d tiles a row, level start %x'
              % best)


main()
