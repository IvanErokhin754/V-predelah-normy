#!/usr/bin/env python3
"""Build the offline dialogue bank with the eSpeak NG formant synthesizer."""
from pathlib import Path
import subprocess
import tempfile
import wave

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
RATE = 22050


def synthesize(text, mode, temporary):
    if not text.strip():
        return np.array([], dtype=float)
    voices = {
        "pa": ("en-us+m2", 157, 43),
        "robot": ("en-us+m1", 164, 40),
        "human": ("ru+m1", 151, 47),
        "whisper": ("ru+whisper", 139, 48),
    }
    voice, pace, pitch = voices[mode]
    subprocess.run(["espeak-ng", "-v", voice, "-s", str(pace), "-p", str(pitch),
                    "-w", str(temporary), text], check=True)
    radio = mode in ("pa", "robot")
    filters = ("highpass=f=215,lowpass=f=2900,acompressor=threshold=0.19:ratio=2"
               if radio else "highpass=f=115,lowpass=f=4200")
    command = ["ffmpeg", "-v", "error", "-i", str(temporary), "-af", filters, "-ac", "1",
               "-ar", str(RATE), "-f", "s16le", "-"]
    raw = np.frombuffer(subprocess.check_output(command), dtype="<i2").astype(float) / 32768.0
    active = np.flatnonzero(abs(raw) > 0.009)
    if active.size == 0:
        return np.array([], dtype=float)
    raw = raw[max(0, active[0] - RATE // 95):active[-1] + RATE // 20]
    raw /= max(abs(raw))
    if radio:
        # Short reflection from a small loudspeaker enclosure, with no gated carrier.
        delay = round(RATE * (0.021 if mode == "pa" else 0.011))
        body = 0.52 * np.tanh(1.05 * raw)
        raw = np.pad(body, (0, delay))
        raw[delay:] += body * (0.09 if mode == "pa" else 0.05)
    else:
        raw *= 0.44 if mode == "human" else 0.36
    fade = min(round(RATE * 0.013), len(raw) // 3)
    raw[:fade] *= np.linspace(0, 1, fade)
    raw[-fade:] *= np.linspace(1, 0, fade)
    return raw


def write(path, values):
    with wave.open(str(path), "wb") as f:
        f.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        f.writeframes((np.clip(values, -1.0, 1.0) * 32767).astype("<i2").tobytes())


def main():
    out = ROOT / "data/audio/voice"
    out.mkdir(parents=True, exist_ok=True)
    for old in out.glob("line_*.wav"):
        old.unlink()
    mapping = []
    with tempfile.TemporaryDirectory() as tmp:
        temporary = Path(tmp) / "voice.wav"
        for index, line in enumerate((ROOT / "tools/dialogue.tsv").read_text().splitlines()):
            mode, ru, spoken = line.split("\t")
            if ru.count("#") != spoken.count("#"):
                raise ValueError(ru)
            name = f"line_{index:02d}"
            for part, text in enumerate(spoken.split("#")):
                audio = synthesize(text, mode, temporary)
                if audio.size:
                    write(out / f"{name}_{part}.wav", audio)
            mapping.append(f"{ru}\t{name}")
        for digit, name in enumerate("zero one two three four five six seven eight nine".split()):
            write(out / f"digit_{digit}.wav", synthesize(name, "pa", temporary))
        write(out / "sector_whisper.wav", synthesize("Здесь кто-нибудь есть?", "whisper", temporary))

        # Short receiver interruption, also used as the interference sample in the task.
        t = np.arange(round(0.46 * RATE)) / RATE
        noise = np.random.default_rng(19).normal(0, 1, size=len(t))
        noise = np.convolve(noise, np.hanning(23) / 11, mode="same")
        env = np.minimum(1.0, t / 0.022) * np.exp(-t * 5.1) * np.minimum(1.0, (0.46 - t) / 0.06)
        write(out / "carrier.wav", env * noise * 0.46)
    (out / "lines.tsv").write_text("\n".join(mapping) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
