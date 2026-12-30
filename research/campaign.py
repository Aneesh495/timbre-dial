"""Capture raw outputs from the product and simulated device entry points."""
import argparse
import json
import platform
import subprocess
import tempfile
from pathlib import Path

import numpy as np
import scipy
from scipy.io import wavfile

from fixtures import ROOT, ARCHIVE, real, select, sha, signals, spec, synthetic
from measure import measure


def run(args):
    return subprocess.run(args, check=True, capture_output=True, text=True, timeout=120).stdout


def revision():
    return run(["git", "-C", ROOT, "rev-parse", "HEAD"]).strip()


def render(binary, source, dest, options):
    args = [binary, "render", source, dest]
    for name, value in options.items():
        args.extend(["--" + name, str(ROOT / value if name == "profile" else value)])
    return json.loads(run(args))


def capture(binary, root, archive):
    if run(["git", "-C", ROOT, "status", "--porcelain", "--untracked-files=no"]):
        raise ValueError("commit tracked source before collecting evidence")
    corpus = select(archive)
    metadata = dict(schema="timbre.evidence.1", source=revision(), mode="offline",
                    microphone=False, archive=ARCHIVE, binary=sha(binary),
                    platform=platform.platform(), python=platform.python_version(),
                    numpy=np.__version__, scipy=scipy.__version__, cases=[], controls=[], sessions=[],
                    tools={tool: run([tool, "--version"]).splitlines()[0]
                           for tool in ("c++", "cmake", "flac")},
                    portaudio=run(["pkg-config", "--modversion", "portaudio-2.0"]).strip())
    for label in ["synthetic", "speech"]:
        folder = root / label
        folder.mkdir()
        for i in range(200):
            config = spec(i, label == "speech")
            key = f"{i:03}"
            source = folder / (key + ".wav")
            dest = folder / (key + "-out.wav")
            if label == "speech":
                name, data = corpus[i]
                (folder / (key + ".flac")).write_bytes(data)
                x, truth = real(data, config["rate"]), None
            else:
                _, x, truth = synthetic(i)
                name = key
            wavfile.write(source, config["rate"], x)
            receipt = render(binary, source, dest, config)
            rate, y = wavfile.read(dest)
            if receipt["frames"] != len(y) or rate != config["rate"]:
                raise ValueError("render receipt mismatch")
            metadata["cases"].append(dict(key=key, name=name, kind=label, config=config,
                                          truth=truth, result=measure(x, y, config, truth)))
            if i % 50 == 49:
                print(label, i + 1, flush=True)
    for name, x in signals().items():
        wavfile.write(root / (name + ".wav"), 48000, x.astype("float32"))
    _, vowel, _ = synthetic(53)
    wavfile.write(root / "vowel.wav", 48000, vowel)
    for name, source, options in comparisons():
        dest = root / (name + ".wav")
        receipt = render(binary, root / (source + ".wav"), dest, options)
        metadata["controls"].append(dict(name=name, input=source, options=options, receipt=receipt))
    long = np.tile(synthetic(0)[1], 180)
    wavfile.write(root / "long.wav", 16000, long)
    receipt = render(binary, root / "long.wav", root / "timed.wav", {"tempo": 1.137})
    metadata["long"] = receipt
    source = root / "session.wav"
    wavfile.write(source, 48000, np.tile(vowel, 4))
    for block in [64, 128, 256, 512, 1024]:
        output = root / f"switch-{block}.wav"
        run([binary.parent / "session", source, str(block), output])
        metadata["sessions"].append(dict(mode="simulated", block=block, frames=192000))
    metadata["hashes"] = {str(f.relative_to(root)): sha(f) for f in sorted(root.rglob("*")) if f.is_file()}
    return metadata


def comparisons():
    yield "dry", "vowel", {"bypass": 1}
    yield "clear", "vowel", {"preset": "Clear"}
    yield "lift", "vowel", {"preset": "Lift"}
    yield "shape", "vowel", {"formant": 4}
    yield "resonance", "vowel", {"resonance": 8}
    yield "breath", "vowel", {"breath": .7}
    yield "whisper", "vowel", {"preset": "Whisper"}
    yield "circuit", "vowel", {"preset": "Circuit"}
    yield "choir", "vowel", {"preset": "Choir"}
    yield "double", "vowel", {"double": .8}
    yield "drive", "vowel", {"drive": .7}
    yield "grains", "vowel", {"preset": "Grains"}
    yield "mix", "vowel", {"pitch": 4, "mix": .5}
    yield "gain", "vowel", {"gain": -6}
    yield "lane", "vowel", {"profile": "presets/arc.dial"}
    yield "noise-off", "noise", {"gate": -35}
    yield "deess", "sibilant", {"deess": 1}
    yield "transient", "impulse", {"pitch": 5, "transient": 1}
    yield "untreated", "impulse", {"pitch": 5, "transient": 0}
    yield "passband", "sweep", {"preset": "Clear"}
    yield "chirped", "chirp", {"pitch": -3}
    yield "coarse", "poor", {"preset": "Copper"}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("archive", type=Path)
    parser.add_argument("dest", type=Path)
    parser.add_argument("--binary", type=Path, default=ROOT / "build/timbre")
    args = parser.parse_args()
    if args.dest.exists():
        raise FileExistsError(args.dest)
    args.dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.dest.parent) as path:
        root = Path(path) / "capture"
        root.mkdir()
        metadata = capture(args.binary.resolve(), root, args.archive)
        (root / "receipt.json").write_text(json.dumps(metadata, indent=2, allow_nan=False))
        root.rename(args.dest)


if __name__ == "__main__":
    main()
