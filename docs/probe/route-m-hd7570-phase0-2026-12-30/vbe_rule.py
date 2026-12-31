"""The HD 7570 BIOS's rule for which VBE modes a monitor allows, as read from
its code at 0EDA, 22AF and 2348, run over the real tables and compared with
the attributes 4F01h gave (V9XBOOT.INI). Then the same with the planned
patches. Usage: vbe_rule.py V9XROM.BIN V9XBOOT.INI"""
import re
import struct
import sys

rom = bytearray(open(sys.argv[1], 'rb').read())
boot = open(sys.argv[2]).read()

# The EDID's eight standard timings (bytes 38-53) and its established bits
# (bytes 35-36, low byte first), from the registry; the monitor's serial
# number is elsewhere in the block and is left out on purpose.
STANDARD = bytes.fromhex('D100D1C0B300A94081808100714FE1C0')
ESTABLISHED = 0x4BA5


def word(at):
    return struct.unpack_from('<H', rom, at)[0]


data = word(word(0x48) + 0x20)
timing, lut = word(data + 4 + 6), word(data + 4 + 26)


def monitor():
    """258A and 23F8: width, height, refresh in the order they are stored."""
    out = []
    for i in range(0, 16, 2):
        if STANDARD[i] == 1:
            continue
        w = (STANDARD[i] + 31) * 8
        n, d = ((10, 16), (3, 4), (4, 5), (9, 16))[STANDARD[i + 1] >> 6]
        out.append((w, w * n // d, (STANDARD[i + 1] & 63) + 60))
    for i in range(12):
        w, h, hz, bit = struct.unpack_from('<4H', rom, 0x26C2 + 8 * i)
        if ESTABLISHED & bit:
            out.append((w, h, hz))
    return out


def entries():
    for at in range(timing + 4, timing + word(timing), 28):
        yield (word(at + 2), word(at + 6), rom[at + 27], rom[at + 26],
               word(at) / 100.0)


def modes():
    for at in range(lut + 4, lut + word(lut), 4):
        internal = word(at + 2) >> 8
        size = next((e[0], e[1]) for e in entries() if e[3] == internal)
        yield word(at), size


def carrier(w, h):
    """22AF: the first stored timing that covers the mode."""
    limit = word(0x22C4)
    for mw, mh, hz in monitor():
        if mw >= limit:
            continue
        found = [e for e in entries() if e[:3] == (mw, mh, hz)]
        if found and (mh << 16 | mw) >= (h << 16 | w):
            return found[0]
    return None


def show(title):
    print(title)
    seen = {}
    for number, (w, h) in modes():
        seen.setdefault((w, h), carrier(w, h))
    for (w, h), c in sorted(seen.items(), key=lambda x: x[0][0] * x[0][1]):
        text = 'refused'
        if c:
            text = 'sent as %dx%d at %d Hz, %.2f MHz' % (c[0], c[1], c[2], c[4])
        print('  %4dx%-4d %s' % (w, h, text))


listed = {int(m, 16): int(a, 16) & 1 for m, a in
          re.findall(r'=m=([0-9a-f]{4}) a=([0-9a-f]{4})', boot)}
model = {n: int(carrier(*size) is not None) for n, size in modes()}
wrong = [n for n in listed if model.get(n) != listed[n]]
print('modes compared %d, allowed %d, refused %d, model disagrees on %d' % (
    len(listed), sum(listed.values()), len(listed) - sum(listed.values()), len(wrong)))
show('As the BIOS is:')

assert rom[0x22C3:0x22C8] == bytes.fromhex('3d40067335')
struct.pack_into('<H', rom, 0x22C4, 1921)
show('Limit at 22C4h raised from 1600 to 1921:')

at = timing + 4 + 28 * 16
assert (word(at + 2), word(at + 6)) == (1920, 1440)
struct.pack_into('<9H', rom, at, 14850, 1920, 280, 1080, 45, 88, 44, 4, 5)
struct.pack_into('<H', rom, at + 24, 0)
show('And 1920x1080 at 148.5 MHz in place of 1920x1440:')
