"""Deterministic speech fixtures and pinned LibriSpeech test-clean selection."""
import hashlib
import io
import subprocess
import tarfile
from pathlib import Path

import numpy as np
from scipy.io import wavfile
from scipy.signal import resample_poly

ROOT = Path(__file__).resolve().parents[1]
ARCHIVE = "39fde525e59672dc6d1551919b1478f724438a95aa55f874b576be21967e6c23"
RATES = (16000, 24000, 44100, 48000, 96000)
BLOCKS = (64, 128, 256, 512, 1024)
PITCH = (-3, 0, 3, 5, -2)
FORMANT = (0, 0, 0, 3, -2)


def sha(path):
    with open(path, "rb") as data:
        return hashlib.file_digest(data, "sha256").hexdigest()


def synthetic(i):
    rate = RATES[i % 5]
    t = np.arange(rate) / rate
    rng = np.random.default_rng(9127 + i)
    f0 = 115 + 5 * (i % 19)
    f1 = 490 + 25 * (i % 9)
    f2 = 1460 + 45 * (i % 13)
    # Two syllables, a stationary vowel, a sibilant and a room tail.
    phase = 2 * np.pi * f0 * (t + .05 * np.maximum(0, t - .68) ** 2)
    y = np.zeros_like(t)
    for h in range(1, min(50, int(rate / (2 * f0)))):
        hz = h * f0
        strength = (.22 * np.exp(-hz / 650) + np.exp(-.5 * ((hz - f1) / 125) ** 2)
                    + .85 * np.exp(-.5 * ((hz - f2) / 175) ** 2))
        y += strength * np.sin(h * phase + rng.uniform(-np.pi, np.pi))
    env = np.interp(t, [0, .07, .13, .21, .65, .69, .74, .78, .94, 1],
                    [0, 0, .6, 1, 1, 0, 0, .65, .2, 0])
    y *= env
    noise = rng.normal(0, .1, len(y))
    y += np.diff(noise, prepend=0) * ((t < .07) | ((t > .69) & (t < .74)))
    y += .045 * np.roll(y, int(.011 * rate)) + rng.normal(0, .002, len(y))
    y *= .42 / np.max(abs(y))
    return rate, y.astype("float32"), [f0, f1, f2]


def real(flac, rate):
    wav = subprocess.run(["flac", "-s", "-d", "-c", "-"], input=flac,
                         stdout=subprocess.PIPE, check=True, timeout=5)
    native, x = wavfile.read(io.BytesIO(wav.stdout))
    if native != 16000 or x.dtype != np.int16 or x.ndim != 1:
        raise ValueError("unexpected source format")
    x = x.astype("float64") / 32768
    if rate != native:
        x = resample_poly(x, rate, native)
    return x.clip(-1, 1).astype("float32")


def select(archive):
    if sha(archive) != ARCHIVE:
        raise ValueError("LibriSpeech archive digest mismatch")
    selected = []
    with tarfile.open(archive, "r|gz") as tar:
        for entry in tar:
            if not entry.name.endswith(".flac") or entry.size > 240000:
                continue
            data = tar.extractfile(entry).read()
            if not 1.5 <= len(real(data, 16000)) / 16000 <= 4:
                continue
            selected.append((Path(entry.name).stem, data))
            if len(selected) == 200:
                return selected
    raise ValueError("incomplete speech selection")


def spec(i, human=False):
    rate = (16000, 24000, 48000)[i % 3] if human else RATES[i % 5]
    return dict(rate=rate, block=BLOCKS[(i // 5) % 5], pitch=PITCH[(i // 25) % 5],
                formant=FORMANT[(i // 25) % 5], gain=(-6, 0, -3)[i % 3],
                tempo=(1, 1, 1, .85, 1.2)[(i // 5) % 5])


def signals():
    rate = 48000
    t = np.arange(rate * 2) / rate
    rng = np.random.default_rng(25)
    base = np.sin(2 * np.pi * 205 * t) * .18
    return {
        "sweep": (.22 * np.sin(2 * np.pi * (80 * t + 3000 * t**2))),
        "chirp": (.17 * np.sin(2 * np.pi * (150 * t + 7200 * t**3 / 12))),
        "noise": (rng.normal(0, .0015, len(t)) + base * (t > 1)),
        "sibilant": (.19 * np.sin(2 * np.pi * 6700 * t) + base),
        "poor": (np.round((base + rng.normal(0, .025, len(t))) * 32) / 32),
        "impulse": np.where(np.arange(len(t)) % 12000 == 0, .83, 0)
    }


if __name__ == "__main__":
    import sys
    for name, data in select(sys.argv[1]):
        print(name, hashlib.sha256(data).hexdigest())
