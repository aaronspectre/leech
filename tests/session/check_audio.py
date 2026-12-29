"""Checks a recording of stub_sender's 1 kHz tone, sent by a clock 2000 ppm fast.

An uninterrupted sine obeys x[n+1] + x[n-1] = 2 cos(w) x[n]; clicks and gaps do not.
"""

import array
import math
import re
import sys
import wave

recording = wave.open(sys.argv[1])
rate = recording.getframerate()
left = array.array("h", recording.readframes(recording.getnframes()))[::2]
start = next((i for i, x in enumerate(left) if abs(x) > 50), len(left))
tone = left[start + rate // 10 : len(left) - rate // 10]
if len(tone) < 4 * rate:
    sys.exit(f"only {len(tone) / rate:.1f} s of sound were recorded")
if not 6000 < max(tone) < 7000:
    sys.exit(f"the tone has the wrong volume: {max(tone)}")

k = 2 * math.cos(2 * math.pi * 1002 / rate)
clicks = sum(abs(a + c - k * b) > 60 for a, b, c in zip(tone, tone[1:], tone[2:]))
if clicks:
    sys.exit(f"{clicks} samples do not continue the tone")

# AudioBuffer aims for 15 ms and corrects a deviation over 4 s, so against this
# drift it approaches 23 ms. A real clock is off by 100 ppm at most; this much
# makes a correction that works the wrong way overflow the buffer within seconds.
SETTLED = 15 + 0.002 * 4000
levels = [float(x) for x in re.findall(r"audio ([\d.]+) ms", open(sys.argv[2]).read())][2:]
if len(levels) < 5:
    sys.exit(f"too few statistics: {levels}")
predicted = SETTLED + (levels[0] - SETTLED) * math.exp(-(len(levels) - 1) / 4)
if abs(levels[-1] - predicted) > 1.5:
    sys.exit(f"the buffer level should have reached {predicted:.1f} ms: {levels}")
print(f"{len(tone) / rate:.1f} s of clean tone, buffer level {levels[-1]} ms, predicted {predicted:.1f} ms")
