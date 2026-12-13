"""Render the original shutdown cue embedded in the DLL."""
from pathlib import Path
import math
import random
import struct
import wave

RATE = 24000
TAU = math.tau
DURATION = 0.52


def pulse(t, at, frequency, decay):
    age = t - at
    if age < 0:
        return 0
    return math.sin(TAU * frequency * age) * math.exp(-decay * age)


def render(path):
    rng = random.Random(76)
    phase = roughness = 0.0
    values = []
    for frame in range(round(DURATION * RATE)):
        t = frame / RATE
        roughness += 0.23 * (rng.uniform(-1, 1) - roughness)
        phase += TAU * max(22, 61 - 114 * t) / RATE
        rundown = (math.sin(phase) + 0.28 * math.sin(phase * 2)) * (0.65 + 0.35 * math.cos(phase * 0.5))
        level = (0.16 * rundown + 0.09 * roughness) * math.exp(-8 * t)
        level += 0.23 * pulse(t, 0.008, 490, 114) + 0.064 * pulse(t, 0.24, 164, 47)
        fade = min(1.0, max(0.0, t * 250), max(0.0, (DURATION - t) * 55))
        values.append(round(max(-1, min(1, level * fade)) * 32767))
    with wave.open(str(path), "wb") as file:
        file.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        file.writeframes(struct.pack(f"<{len(values)}h", *values))


if __name__ == "__main__":
    render(Path(__file__).with_name("stop.wav"))
