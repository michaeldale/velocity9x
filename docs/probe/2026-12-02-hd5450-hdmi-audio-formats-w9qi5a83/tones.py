"""Print, for one second of a stereo WAV starting at argv[2] s, each
channel's level at each frequency listed in argv[3:]."""
import math
import struct
import sys
import wave

w = wave.open(sys.argv[1])
rate = w.getframerate()
w.setpos(int(float(sys.argv[2]) * rate))
raw = struct.unpack("<%dh" % (rate * 2), w.readframes(rate))
chans = {"L": raw[0::2], "R": raw[1::2]}


def goertzel(seg, f):
    k = 2 * math.cos(2 * math.pi * f / rate)
    a = b = 0.0
    for x in seg:
        a, b = x + k * a - b, a
    return math.sqrt(max(a * a + b * b - k * a * b, 0)) / len(seg)


for name, seg in chans.items():
    print(name, " ".join("%s=%.0f" % (f, goertzel(seg, float(f)))
                         for f in sys.argv[3:]))
