#!/usr/bin/env python3
"""Edit the CC0 Foley used by Norma. Requires ffmpeg and numpy."""
import argparse
from pathlib import Path
import subprocess
import wave

import numpy as np

RATE = 22_050
OUTPUT = Path(__file__).resolve().parents[1] / "data/audio/effects"


def level(samples, peak):
    return samples * (peak / max(np.max(np.abs(samples)), 1e-8))


def fade(samples, attack, release):
    a, r = round(attack * RATE), round(release * RATE)
    if a:
        samples[:a] *= np.linspace(0.0, 1.0, a)
    if r:
        samples[-r:] *= np.linspace(1.0, 0.0, r)
    return samples


def decode(path, *, speed=1.0, low=2200, high=65, start=0.0, end=None, duration=None):
    filters = (f"highpass=f={high},lowpass=f={low},aresample=44100,"
               f"asetrate={round(44100 * speed)},aresample={RATE}")
    command = ["ffmpeg", "-v", "error", "-i", str(path), "-af", filters,
               "-ac", "1", "-ar", str(RATE), "-f", "s16le", "-"]
    data = np.frombuffer(subprocess.check_output(command), dtype="<i2").astype(float) / 32768
    data = data[round(start * RATE):round(end * RATE) if end is not None else None]
    if duration is not None:
        data = data[:round(duration * RATE)]
    return fade(data, min(0.006, len(data) / RATE / 4), min(0.055, len(data) / RATE / 3))


def combine(seconds, *layers):
    out = np.zeros(round(seconds * RATE))
    for start, clip, peak in layers:
        at = round(start * RATE)
        length = min(len(clip), len(out) - at)
        if length > 0:
            out[at:at + length] += level(clip, peak)[:length]
    return fade(out, 0.006, 0.045)


def write(name, clip, peak):
    with wave.open(str(OUTPUT / (name + ".wav")), "wb") as file:
        file.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        file.writeframes(np.rint(level(clip, peak) * 32767).astype("<i2").tobytes())


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path, help="CC0 recordings and a rubberduck/ subdirectory")
    sources = parser.parse_args().source
    OUTPUT.mkdir(parents=True, exist_ok=True)

    def kenney(name, **kwargs):
        return decode(sources / (name + ".ogg"), **kwargs)

    def metal(name, **kwargs):
        return decode(sources / "rubberduck" / (name + ".ogg"), **kwargs)

    # Different takes and modest weight changes, without motor noises on every step.
    for i, take in enumerate((0, 3, 1, 4, 2)):
        shoe = f"footstep_concrete_{take:03d}"
        plate = f"impactMetal_heavy_{(0, 3, 4, 1, 0)[i]:03d}"
        sole = kenney(shoe, low=2400, speed=0.91 + i * 0.024, duration=0.17)
        write(f"player_{i + 1}", sole, (0.24, 0.20, 0.23, 0.22, 0.21)[i])
        grounded = kenney(shoe, low=1350, high=58, speed=0.73 + i * 0.028, duration=0.20)
        hinge = kenney(plate, low=1250, high=76, speed=0.76 + i * 0.025, duration=0.17)
        step = combine(0.26, (0.0, grounded, 0.27), (0.017 + 0.003 * i, hinge, 0.15))
        write(f"guard_{i + 1}", step, (0.29, 0.25, 0.28, 0.25, 0.27)[i])
        heavy = combine(0.29, (0.0, grounded, 0.29), (0.023 + 0.003 * i, hinge, 0.20))
        write(f"guard_heavy_{i + 1}", heavy, (0.36, 0.33, 0.35, 0.32, 0.34)[i])

    lock = kenney("metalLatch", low=2400, high=100, duration=0.23)
    release = metal("metal_open_01", low=2000, speed=0.88, duration=0.35)
    sliding = metal("metal_sheet_06", low=1220, high=105, speed=0.72, duration=0.68)
    rails = metal("tools_06", low=1520, high=115, speed=0.70, duration=0.67)
    stop = metal("metal_close_01", low=1800, speed=0.91, duration=0.31)
    slam = metal("metal_slam_01", low=1150, speed=0.77, duration=0.36)
    write("lock", lock, 0.23)
    write("door_open", combine(0.94, (0.01, release, 0.23), (0.15, rails, 0.25), (0.65, stop, 0.07)), 0.34)
    write("door_close", combine(0.95, (0.0, rails, 0.18), (0.50, sliding, 0.10), (0.76, stop, 0.34)), 0.40)
    write("heavy_open", combine(1.52, (0.04, release, 0.29), (0.27, sliding, 0.23),
                                (0.62, rails, 0.17), (1.12, stop, 0.16)), 0.46)
    write("heavy_close", combine(1.54, (0.02, rails, 0.18), (0.49, sliding, 0.23),
                                 (1.19, slam, 0.43)), 0.49)

    breath = decode(sources / "breathing tired.wav", high=170, low=2400, start=1.21, end=1.84)
    write("exhale", fade(breath, 0.05, 0.13), 0.35)
    impact = kenney("impactMetal_heavy_003", low=1450, speed=0.90, duration=0.19)
    tail = metal("metal_hit_03", low=900, speed=0.86, duration=0.29)
    write("knock", combine(0.57, (0.0, impact, 0.31), (0.31, tail, 0.25)), 0.34)
    write("servo", combine(0.35, (0.02, rails, 0.12), (0.18, lock, 0.22)), 0.27)
    write("impact", metal("metal_hit_03", speed=0.69, low=500, duration=0.37), 0.38)
    pressure = metal("tools_09", speed=0.60, low=1100, duration=0.8)
    write("motor", combine(1.20, (0.03, pressure, 0.37), (0.30, rails, 0.22)), 0.43)
    write("break", combine(0.86, (0.02, slam, 0.43), (0.10, sliding, 0.22), (0.50, tail, 0.12)), 0.55)
    write("lever", combine(0.55, (0.02, lock, 0.20), (0.16, stop, 0.34)), 0.39)

    tap = kenney("metalClick", low=2900, high=280, duration=0.080)
    write("key", tap, 0.22)
    write("select", tap, 0.10)
    write("confirm", combine(0.20, (0.0, tap, 0.17), (0.075, lock, 0.12)), 0.19)
    write("button", combine(0.16, (0.0, tap, 0.24), (0.06, lock, 0.14)), 0.25)


if __name__ == "__main__":
    main()
