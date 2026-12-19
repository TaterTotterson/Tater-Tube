"""Synthesize the short, optional Game Center connection sound."""
import math
import struct
import wave
from pathlib import Path

RATE = 24000
samples = [0.0] * (RATE * 2)


def tone(start, duration, frequency, end=None, gain=0.055):
    """Linear chirp with short fades to avoid clicks at either end."""
    offset = round(start * RATE)
    slope = ((end or frequency) - frequency) / duration
    for i in range(round(duration * RATE)):
        t = i / RATE
        fade = min(1, t / 0.005, (duration - t) / 0.006)
        phase = math.tau * (frequency * t + slope * t * t / 2)
        samples[offset + i] += gain * fade * math.sin(phase)


tone(0, 0.18, 350)
tone(0, 0.18, 440)
for index, digit in enumerate("5550198"):
    row, column = divmod((int(digit) or 11) - 1, 3)
    start = 0.21 + index * 0.085
    tone(start, 0.065, (697, 770, 852, 941)[row])
    tone(start, 0.065, (1209, 1336, 1477)[column])
tone(0.89, 0.21, 1820)
tone(1.12, 0.15, 860, 2130)
for i in range(22):
    tone(1.29 + 0.022 * i, 0.02, 700 + i * 761 % 1430, 990 + i * 317 % 1100)
tone(1.79, 0.08, 940)
tone(1.87, 0.09, 1410)

output = Path(__file__).resolve().parents[1] / "assets/audio/menu/dial-up.wav"
with wave.open(str(output), "wb") as wav:
    wav.setparams((1, 2, RATE, 0, "NONE", ""))
    wav.writeframes(b"".join(struct.pack("<h", round(x * 32767)) for x in samples))
