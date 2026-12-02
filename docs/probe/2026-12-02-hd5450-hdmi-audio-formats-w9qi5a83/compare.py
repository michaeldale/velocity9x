"""Compare a captured recording against its source file.

argv: source.raw capture.raw search_from_s search_to_s
Both inputs are mono signed 16-bit little-endian at 8 kHz (ffmpeg -ac 1
-ar 8000 -f s16le), the capture already mono-mixed because the MS2109
dongle delivers identical channels.

1. Find where the source starts in the capture from 20 ms envelopes.
2. Walk the source in 1 s blocks; for each, find the best sample lag
   within +-12 samples of the running lag and report the normalised
   correlation. Lag drift over the run is the playback rate error; a block
   with low correlation is a dropout or a glitch.
"""
import math
import struct
import sys

RATE = 8000
ENV = RATE // 50


def load(path):
    with open(path, "rb") as f:
        data = f.read()
    return struct.unpack("<%dh" % (len(data) // 2), data)


src = load(sys.argv[1])
cap = load(sys.argv[2])
lo = int(float(sys.argv[3]) * RATE)
hi = int(float(sys.argv[4]) * RATE)


def envelope(x):
    return [math.sqrt(sum(v * v for v in x[i:i + ENV]) / ENV)
            for i in range(0, len(x) - ENV, ENV)]


def corr(a, b):
    n = min(len(a), len(b))
    if n == 0:
        return 0.0
    ma = sum(a[:n]) / n
    mb = sum(b[:n]) / n
    sab = saa = sbb = 0.0
    for i in range(n):
        x = a[i] - ma
        y = b[i] - mb
        sab += x * y
        saa += x * x
        sbb += y * y
    if saa == 0 or sbb == 0:
        return 0.0
    return sab / math.sqrt(saa * sbb)


src_env = envelope(src[:RATE * 20])
cap_env = envelope(cap[lo:hi])
best = max(range(len(cap_env) - len(src_env)),
           key=lambda k: corr(src_env, cap_env[k:k + len(src_env)]))
offset = lo + best * ENV

# Refine to the sample on the first second of non-silent source.
first = next(i for i in range(0, len(src), RATE)
             if max(abs(v) for v in src[i:i + RATE]) > 1000)
offset = max(range(offset - ENV, offset + ENV),
             key=lambda k: corr(src[first:first + RATE],
                                cap[k + first:k + first + RATE]))
print("source starts at %.3f s in the capture" % (offset / RATE))

lag = 0
rows = []
for block in range(first, len(src) - RATE, RATE):
    seg = src[block:block + RATE]
    if max(abs(v) for v in seg) < 1000:
        continue
    candidates = range(lag - 12, lag + 13)
    scores = [(corr(seg, cap[offset + block + k:offset + block + k + RATE]), k)
              for k in candidates]
    score, lag = max(scores)
    rows.append((block / RATE, score, lag))

low = [r for r in rows if r[1] < 0.9]
print("blocks %d, median corr %.3f, min corr %.3f, blocks < 0.9: %d"
      % (len(rows), sorted(r[1] for r in rows)[len(rows) // 2],
         min(r[1] for r in rows), len(low)))
print("lag first %d, last %d samples at 8 kHz over %.0f s"
      % (rows[0][2], rows[-1][2], rows[-1][0] - rows[0][0]))
for t, score, k in low[:20]:
    print("  low at %.0f s: corr %.3f lag %d" % (t, score, k))
