"""Prepare a randomized, level-matched comparison for a consenting listener."""
import argparse
import json
import secrets
from pathlib import Path
import numpy as np
from scipy.io import wavfile
from campaign import render
from measure import rms


def prepare(binary, root, folder):
    folder.mkdir(mode=0o700)
    key = []
    for i, name in enumerate(["Copper", "Whisper", "Glass", "Choir", "Circuit", "Grains"]):
        source = root / "speech" / f"{i:03}.wav"
        choices = ["Lift", name]
        secrets.SystemRandom().shuffle(choices)
        key.append(choices)
        for choice, label in zip(choices, "AB"):
            path = folder / f"{i+1}-{label}.wav"
            render(binary, source, path, {"preset": choice})
            rate, x = wavfile.read(path)
            x = x * min(.07 / max(rms(x), 1e-8), .85 / max(abs(x)))
            wavfile.write(path, rate, x.astype("float32"))
    (folder / "private-key.json").write_text(json.dumps(key))
    (folder / "scores.csv").write_text("pair,choice,naturalness,intelligibility\n" +
        "".join(f"{i},{label},,\n" for i in range(1, 7) for label in "AB"))


def score(folder):
    import csv
    key = json.loads((folder / "private-key.json").read_text())
    rows = list(csv.DictReader((folder / "scores.csv").read_text().splitlines()))
    if len(rows) != 12:
        raise ValueError("expected 12 ratings")
    for i, row in enumerate(rows):
        if int(row["pair"]) != i // 2 + 1 or row["choice"] != "AB"[i % 2]:
            raise ValueError("unexpected trial order")
        values = [int(row[name]) for name in ("naturalness", "intelligibility")]
        if not all(1 <= x <= 5 for x in values):
            raise ValueError("ratings must be 1 through 5")
        print(i // 2 + 1, key[i // 2][i % 2], *values)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("folder", type=Path)
    parser.add_argument("--evidence", type=Path)
    parser.add_argument("--binary", type=Path, default=Path("build/timbre"))
    parser.add_argument("--consent", action="store_true", required=True)
    args = parser.parse_args()
    if args.evidence:
        prepare(args.binary, args.evidence, args.folder)
    else:
        score(args.folder)
