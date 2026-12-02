"""Find the tone regions in a stereo 48 kHz WAV and report, per region,
its start, duration, each channel's RMS and peak frequency (Goertzel scan,
coarse then fine on the middle second)."""
import math
import struct
import sys
import wave

w = wave.open(sys.argv[1])
rate = w.getframerate()
n = w.getnframes()
raw = struct.unpack("<%dh" % (n * 2), w.readframes(n))
left = raw[0::2]
right = raw[1::2]

STEP = rate // 10
FLOOR = float(sys.argv[2]) if len(sys.argv) > 2 else 300.0


def rms(seg):
    return math.sqrt(sum(x * x for x in seg) / len(seg)) if seg else 0.0


def goertzel(seg, f):
    k = 2 * math.cos(2 * math.pi * f / rate)
    a = b = 0.0
    for x in seg:
        a, b = x + k * a - b, a
    return math.sqrt(max(a * a + b * b - k * a * b, 0)) / len(seg)


def peak(seg):
    coarse = seg[:4800]
    best = max(range(300, 2000, 10), key=lambda f: goertzel(coarse, f))
    fine = [best - 10 + i * 0.25 for i in range(81)]
    return max(fine, key=lambda f: goertzel(seg, f))


levels = [max(rms(left[i:i + STEP]), rms(right[i:i + STEP]))
          for i in range(0, n - STEP, STEP)]
regions = []
start = None
for index, level in enumerate(levels):
    if level > FLOOR and start is None:
        start = index
    elif level <= FLOOR and start is not None:
        regions.append((start, index))
        start = None
if start is not None:
    regions.append((start, len(levels)))

print("start_s dur_s   L_rms   R_rms   L_Hz     R_Hz")
for first, last in regions:
    middle = (first + last) // 2 * STEP
    seg_l = left[middle - rate // 2:middle + rate // 2]
    seg_r = right[middle - rate // 2:middle + rate // 2]
    l_rms, r_rms = rms(seg_l), rms(seg_r)
    l_hz = peak(seg_l) if l_rms > 100 else 0.0
    r_hz = peak(seg_r) if r_rms > 100 else 0.0
    print("%6.1f %5.1f %7.0f %7.0f %8.2f %8.2f"
          % (first / 10.0, (last - first) / 10.0, l_rms, r_rms, l_hz, r_hz))
