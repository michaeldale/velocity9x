"""The HDMI audio format round: one WAV per format, each a 6 s tone at its
own frequency so the capture can tell them apart and check the pitch.
Stereo files put the tone in both channels, except the channel test, which
has a different tone in each."""
import math
import os
import struct
import sys
import wave

OUT = sys.argv[1]
SECONDS = 6
AMPLITUDE = 0.4

# name, rate, bits, channels, left Hz, right Hz
FILES = [
    ("F01M0811", 11025, 8, 1, 500, 500),
    ("F02S0822", 22050, 8, 2, 600, 600),
    ("F03M1622", 22050, 16, 1, 700, 700),
    ("F04S1632", 32000, 16, 2, 800, 800),
    ("F05S1644", 44100, 16, 2, 900, 900),
    ("F06S1648", 48000, 16, 2, 1000, 1000),
    ("F07M1644", 44100, 16, 1, 1100, 1100),
    ("F08LR44", 44100, 16, 2, 1200, 1500),
    ("F09S0844", 44100, 8, 2, 1300, 1300),
]


def sample(bits, value):
    if bits == 8:
        return struct.pack("<B", int(128 + 127 * value))
    return struct.pack("<h", int(32767 * value))


for name, rate, bits, channels, left, right in FILES:
    frames = []
    for i in range(rate * SECONDS):
        l = AMPLITUDE * math.sin(2 * math.pi * left * i / rate)
        r = AMPLITUDE * math.sin(2 * math.pi * right * i / rate)
        frame = sample(bits, l)
        if channels == 2:
            frame += sample(bits, r)
        frames.append(frame)
    path = os.path.join(OUT, name + ".WAV")
    with wave.open(path, "wb") as out:
        out.setnchannels(channels)
        out.setsampwidth(bits // 8)
        out.setframerate(rate)
        out.writeframes(b"".join(frames))
    print(name, rate, bits, channels, left, right, os.path.getsize(path))
