"""Print the left-channel RMS of a 48 kHz stereo WAV in 0.25 s steps from
argv[2] s for argv[3] s."""
import math
import struct
import sys
import wave

w = wave.open(sys.argv[1])
rate = w.getframerate()
w.setpos(int(float(sys.argv[2]) * rate))
count = int(float(sys.argv[3]) * rate)
raw = struct.unpack("<%dh" % (count * 2), w.readframes(count))
left = raw[0::2]
step = rate // 4
row = []
for i in range(0, count - step + 1, step):
    seg = left[i:i + step]
    row.append("%.0f" % math.sqrt(sum(x * x for x in seg) / len(seg)))
print(" ".join(row))
