"""Check host captures of V9XFRNT's grid: grid2.py <folder> <8|16|32>."""
import glob
import os
import sys
from PIL import Image

NAMES = ('LockRect LockWhole Fill BltVideo BltSystem BltKeyed GetDC '
         'BltStretch BltFast').split()
C565 = [0xf800, 0x07e0, 0x001f, 0xffe0, 0xf81f, 0x07ff, 0xffff, 0x8410, 0xfc00]
BPP = int(sys.argv[2])


def rgb(c):
    r, g, b = c >> 11, (c >> 5) & 63, c & 31
    if BPP == 8:
        return ((r >> 2) * 255 // 7, (g >> 3) * 255 // 7, (b >> 3) * 85)
    return (r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2)


def near(a, b):
    """The DAC has 6 bits a colour at 8 bpp."""
    return max(abs(x - y) for x, y in zip(a, b)) <= (4 if BPP == 8 else 0)


for path in sorted(glob.glob(sys.argv[1] + '/f*.png')):
    im = Image.open(path).convert('RGB')
    name = os.path.basename(path)
    if not near(im.getpixel((5, 5)), rgb(8)):
        print(name, im.size, 'no grid', im.getpixel((5, 5)))
        continue
    bad = []
    for i, n in enumerate(NAMES):
        x0 = 20 + i * 60
        for y in range(38, 90):
            for x in range(x0 - 2, x0 + 50):
                inside = 40 <= y < 88 and x0 <= x < x0 + 48
                want = rgb(C565[i]) if inside else rgb(8)
                if n == 'BltKeyed' and y >= 64:
                    want = rgb(8)
                if not near(im.getpixel((x, y)), want):
                    bad.append((n, x, y, im.getpixel((x, y)), want))
    ramp = 0
    for x in range(512):
        for y, c in ((168, (x >> 4) << 11), (184, (x >> 3) << 5), (200, x >> 4)):
            ramp += not near(im.getpixel((x, y)), rgb(c))
    edge = sum(not near(im.getpixel((im.size[0] - 1, y)), (255, 255, 255))
               for y in range(im.size[1]))
    page = 2 if near(im.getpixel((100, 216)), (255, 255, 255)) else 1
    cells = sorted({b[0] for b in bad})
    print(name, im.size, 'page', page, 'grid',
          'EXACT' if not bad else 'BAD %s e.g. %s' % (cells, bad[0]), 'ramps',
          'EXACT' if not ramp else '%d wrong' % ramp, 'edge',
          'EXACT' if not edge else '%d wrong' % edge)
