"""Nanoseconds a pixel from V9XSOFT.INI: python read.py <report>..."""
import sys

CASES = ("RAM", "VRAM", "TargetRAM", "DepthRAM", "TextureRAM",
         "TargetDepthRAM")
SCENES = ("Gouraud", "Point", "Bilinear", "Depth", "Alpha")
# The one large triangle of these scenes, in pixels (v9x_bench_frame).
PIXELS = abs((5104 - 3) * (3824 - 1) - (17 - 3) * (9 - 1)) / 2 / 256


def middle(values, prefix, counter):
    return sorted(int(values["%s_%d_Us" % (prefix, i)]) /
                  int(values["%s_%d_%s" % (prefix, i, counter)])
                  for i in range(3))[1]


for path in sys.argv[1:]:
    v = {}
    for line in open(path, encoding="ascii"):
        key, equals, value = line.strip().partition("=")
        if equals:
            v[key] = value
    if v["Result"] != "PASS" or v["VramAvailable"] != "1":
        raise SystemExit(path + ": not a whole run")
    print(path)
    print("ns a pixel     " + "".join("%10s" % s for s in SCENES))
    for case in CASES:
        print("%-15s" % case + "".join(
            "%10.1f" % (1000 * middle(v, case + "_" + s, "Frames") / PIXELS)
            for s in SCENES))
    same = all(len({v["%s_%s_%s" % (c, s, h)] for c in CASES}) == 1
               for s in ("Small",) + SCENES for h in ("Hash", "ZHash"))
    print("pictures the same in every case: %s" % same)
    size = 320 * 240 * 2
    for name, key in (("read RAM", "RAM_Read"), ("read VRAM", "VRAM_Read"),
                      ("write VRAM", "VRAM_Write"),
                      ("copy RAM to VRAM", "Copy")):
        print("%-17s %8.1f MB/s" % (name, size / middle(v, key, "Passes")))
    print("copying 1024x768x16 out: %.2f ms" % (
        middle(v, "Copy", "Passes") / size * 1024 * 768 * 2 / 1000))
