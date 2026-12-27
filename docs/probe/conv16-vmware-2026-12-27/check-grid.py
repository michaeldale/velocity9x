"""Check host captures of V9XFRNT's grid against the exact expected colours."""
import sys, glob, os
from PIL import Image

NAMES = 'LockRect LockWhole Fill BltVideo BltSystem BltKeyed GetDC BltStretch BltFast'.split()
C565 = [0xf800, 0x07e0, 0x001f, 0xffe0, 0xf81f, 0x07ff, 0xffff, 0x8410, 0xfc00]


def rgb(c):
    r, g, b = c >> 11, (c >> 5) & 63, c & 31
    return (r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2)


for path in sorted(glob.glob(sys.argv[1] + '/f*.png')):
    im = Image.open(path).convert('RGB')
    name = os.path.basename(path)
    if im.size != (640, 480) or im.getpixel((5, 5)) != rgb(8):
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
                if im.getpixel((x, y)) != want:
                    bad.append((n, x, y, im.getpixel((x, y)), want))
    ramp = 0
    for x in range(512):
        for y, c in ((168, (x >> 4) << 11), (184, (x >> 3) << 5), (200, x >> 4)):
            ramp += im.getpixel((x, y)) != rgb(c)
    page = 2 if im.getpixel((100, 216)) == (255, 255, 255) else 1
    cells = sorted({b[0] for b in bad})
    print(name, 'page', page, 'grid', 'EXACT' if not bad else 'BAD %s e.g. %s' % (cells, bad[0]),
          'ramps', 'EXACT' if not ramp else '%d wrong' % ramp)
