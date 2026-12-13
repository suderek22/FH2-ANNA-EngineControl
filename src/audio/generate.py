"""Render the original starter and shutdown cues embedded in the DLL."""
from pathlib import Path
import math
import random
import struct
import wave

RATE = 24000
TAU = math.tau


def pulse(t, at, frequency, decay):
    age = t - at
    if age < 0:
        return 0
    return math.sin(TAU * frequency * age) * math.exp(-decay * age)


def fade(t, end):
    return min(1.0, max(0.0, t * 250), max(0.0, (end - t) * 55))


def render(path, duration, startup):
    rng = random.Random(30 if startup else 76)
    phase = roughness = 0.0
    values = []
    for frame in range(round(duration * RATE)):
        t = frame / RATE
        roughness += 0.23 * (rng.uniform(-1, 1) - roughness)
        if startup:
            phase += TAU * (41 + 32 * min(t / 0.65, 1)) / RATE
            churn = (0.62 + 0.38 * math.sin(phase * 0.48)) ** 2
            gear = (math.sin(phase * 4.0) + 0.38 * math.sin(phase * 7.0))
            motor = (0.20 * math.sin(phase) + 0.078 * gear + 0.13 * roughness) * churn
            motor *= fade(t - 0.035, 0.615)
            catch = sum(pulse(t, at, freq, 28) for at, freq in ((0.65, 107), (0.702, 146), (0.742, 179)))
            level = motor + 0.10 * catch + 0.23 * pulse(t, 0.007, 520, 105)
        else:
            phase += TAU * max(22, 61 - 114 * t) / RATE
            rundown = (math.sin(phase) + 0.28 * math.sin(phase * 2)) * (0.65 + 0.35 * math.cos(phase * 0.5))
            level = (0.16 * rundown + 0.09 * roughness) * math.exp(-8 * t)
            level += 0.23 * pulse(t, 0.008, 490, 114) + 0.064 * pulse(t, 0.24, 164, 47)
        values.append(round(max(-1, min(1, level * fade(t, duration))) * 32767))
    with wave.open(str(path), "wb") as file:
        file.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        file.writeframes(struct.pack(f"<{len(values)}h", *values))


if __name__ == "__main__":
    directory = Path(__file__).parent
    render(directory / "start.wav", 0.86, True)
    render(directory / "stop.wav", 0.52, False)
