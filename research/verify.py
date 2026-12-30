"""Verify captured data. Regenerate sources and re-run the renderer by default."""
import argparse
import csv
import json
import tempfile
from pathlib import Path

import numpy as np
from scipy.io import wavfile

from fixtures import ARCHIVE, ROOT, real, sha, signals, spec, synthetic
from campaign import comparisons, render, revision, run
from measure import measure, rms


def check(condition, reason):
    if not condition:
        raise ValueError(reason)


def load_wave(path, rate):
    actual, data = wavfile.read(path)
    check(actual == rate and data.dtype == np.float32 and data.ndim == 1, str(path))
    check(np.isfinite(data).all(), "nonfinite audio")
    return data


def exact(a, b, message):
    check(a.shape == b.shape and np.array_equal(a, b), message)


def metadata(receipt, expected):
    check(receipt["schema"] == "timbre.evidence.1" and receipt["archive"] == ARCHIVE, "schema")
    check(receipt["source"] == expected, "source SHA")
    check(receipt["microphone"] is False and receipt["mode"] == "offline", "capture origin")
    check(len(receipt["cases"]) == 400 and len(receipt["sessions"]) == 5, "workload size")
    check(len(receipt["controls"]) == len(list(comparisons())), "control count")


def case(root, item, i, kind, pins, replay):
    key = f"{i:03}"
    config = spec(i, kind == "speech")
    check(item["kind"] == kind and item["key"] == key and item["config"] == config, "case parameters")
    path = root / kind / key
    source = path.with_suffix(".wav")
    dest = path.with_name(key + "-out.wav")
    rate = config["rate"]
    x, y = load_wave(source, rate), load_wave(dest, rate)
    if kind == "speech":
        name, digest = pins[i]
        encoded = path.with_suffix(".flac")
        check(item["name"] == name and sha(encoded) == digest, "licensed source pin")
        truth = None
        expected = real(encoded.read_bytes(), rate)
    else:
        check(item["name"] == key, "synthetic id")
        _, expected, truth = synthetic(i)
    check(item["truth"] == truth, "ground truth")
    exact(x, expected, "source data")
    check(item["result"] == measure(x, y, config, truth), "recomputed measurements")
    if replay:
        rerender(replay, source, y, config)


def rerender(binary, source, observed, config):
    with tempfile.TemporaryDirectory() as path:
        dest = Path(path) / "replay.wav"
        receipt = render(binary, source, dest, config)
        result = load_wave(dest, receipt["rate"])
        exact(observed, result, "render replay mismatch")


def check_controls(root, receipt, replay):
    for name, x in signals().items():
        exact(load_wave(root / (name + ".wav"), 48000), x.astype("float32"), "probe fixture")
    exact(load_wave(root / "vowel.wav", 48000), synthetic(53)[1], "comparison fixture")
    data = {}
    for row, (name, source, options) in zip(receipt["controls"], comparisons(), strict=True):
        check((row["name"], row["input"], row["options"]) == (name, source, options), "control identity")
        src = root / (source + ".wav")
        x = load_wave(src, 48000)
        y = load_wave(root / (name + ".wav"), 48000)
        check(row["receipt"] == dict(mode="offline", frames=len(x), rate=48000, channels=1, block=256)
              and len(x) == len(y) and np.max(abs(y)) <= .980001, "comparison receipt")
        if replay:
            rerender(replay, src, y, options)
        if name == "dry":
            exact(x, y, "dry identity")
        elif name == "passband":
            error = rms(y[1200:-1200] - x[1200:-1200]) / rms(x[1200:-1200])
            check(error < .002, "passband")
            data["passband_relative_rms"] = error
        else:
            check(rms(y-x) > .0001, "inactive control " + name)
        if name == "mix":
            wet = load_wave(root / "lift.wav", 48000)
            check(rms(y - (wet+x)*.5) < .00001, "mix balance")
        if name == "gain":
            data["gain_db"] = 20 * np.log10(rms(y)/rms(x))
            check(abs(data["gain_db"] + 6) < .15, "gain")
        if name == "noise-off":
            data["noise_db"] = 20 * np.log10(rms(y[24000:42000])/rms(x[24000:42000]))
            check(data["noise_db"] < -10, "gate")
        if name == "deess":
            data["deess_db"] = 20 * np.log10(rms(y[24000:42000])/rms(x[24000:42000]))
            check(data["deess_db"] < -1, "de-ess")
        if name in ("lift", "shape"):
            config = dict(rate=48000, pitch=4 if name == "lift" else 0, formant=4 if name == "shape" else 0, tempo=1)
            data[name] = measure(x, y, config, synthetic(53)[2])
    lift, shape = data["lift"], data["shape"]
    check(lift["pitch_pct"] < 1 and max(lift["formant_error_hz"]) < 120, "pitch-only target")
    check(shape["pitch_pct"] < 1 and max(shape["formant_error_hz"]) < 120, "formant-only target")
    check(shape["formants_out"][1] > shape["formants_in"][1] * 1.15, "formant motion")
    x = load_wave(root / "long.wav", 16000)
    exact(x, np.tile(synthetic(0)[1], 180), "long source")
    y = load_wave(root / "timed.wav", 16000)
    check(len(y) == round(len(x)/1.137) and receipt["long"]["frames"] == len(y), "long drift")
    data["long_frames"] = len(y)
    check(np.max(abs(y)) <= .980001, "long output ceiling")
    check(receipt["long"] == dict(mode="offline", frames=len(y), channels=1, block=256, rate=16000),
          "long receipt")
    if replay:
        rerender(replay, root / "long.wav", y, {"tempo": 1.137})
    return data


def session(root, item, block, replay):
    check(item == dict(mode="simulated", block=block, frames=192000), "session contract")
    x = load_wave(root / "session.wav", 48000)
    exact(x, np.tile(synthetic(53)[1], 4), "session source")
    output = root / f"switch-{block}.wav"
    y = load_wave(output, 48000)
    check(len(y) == len(x) and max(abs(y)) <= .900001, "callback output")
    with open(str(output) + ".csv") as file:
        rows = list(csv.DictReader(file))
    offsets, times, changes = 0, [], []
    for row in rows:
        n = min(block, len(y) - offsets)
        check(n > 0 and int(row["first"]) == offsets and int(row["frames"]) == n, "callback clock")
        check(int(row["dropouts"]) == 0, "simulated dropout")
        elapsed = float(row["elapsed_us"])
        check(0 < elapsed < 1e6, "elapsed microseconds")
        times.append(elapsed)
        check(int(row["misses"]) >= (0 if len(times) == 1 else int(rows[len(times)-2]["misses"])) and
              int(row["misses"]) <= len(times), "deadline counter")
        expected = ["Lift", "Whisper", "Bypass", "Choir"][int(offsets // 48000)]
        check(row["preset"] == expected, "substituted preset")
        check(abs(float(row["peak"]) - max(abs(y[offsets:offsets+n]))) < .00001, "meter peak")
        if offsets and (offsets - block) // 48000 != offsets // 48000:
            changes.append(offsets)
        offsets += n
    check(offsets == len(y) and len(changes) == 3, "missing callbacks")
    exact(y[100000:140000], x[100000-1024:140000-1024], "aligned bypass")
    transitions = [float(max(abs(np.diff(y[i-100:i+1600])))) for i in changes]
    if replay:
        with tempfile.TemporaryDirectory() as path:
            dest = Path(path) / "replay.wav"
            run([replay.parent / "session", root / "session.wav", str(block), dest])
            exact(y, load_wave(dest, 48000), "simulated output replay")
    check(max(transitions) < .25, "large transition step")
    return dict(block=block, frames=len(y), callbacks=len(rows), max_us=max(times),
                median_us=float(np.median(times)), p95_us=float(np.percentile(times, 95)),
                deadline_misses=int(rows[-1]["misses"]), outer_misses=sum(t > 1e6 * int(r["frames"])/48000
                for t, r in zip(times, rows)), transition_steps=transitions)


def summary(rows):
    errors = [r["pitch_pct"] for r in rows if r["pitch_pct"] is not None]
    return dict(count=len(rows), matched=len(errors), missing=len(rows)-len(errors),
                median_pitch_pct=float(np.median(errors)), p95_pitch_pct=float(np.percentile(errors, 95)),
                median_formant_hz=np.median([r["formant_error_hz"] for r in rows], axis=0).tolist(),
                peak=max(r["peak"] for r in rows), max_step=max(r["max_step"] for r in rows),
                min_gain_db=min(r["gain_db"] for r in rows), max_gain_db=max(r["gain_db"] for r in rows))


def verify(root, binary, expected):
    receipt = json.loads((root / "receipt.json").read_text())
    metadata(receipt, expected)
    if binary:
        check(sha(binary) == receipt["binary"], "renderer digest")
    files = {str(f.relative_to(root)): sha(f) for f in root.rglob("*") if f.is_file() and f.name != "receipt.json"}
    check(files == receipt["hashes"], "artifact digest or inventory")
    pins = [line.split() for line in (ROOT / "research/test-clean.sha256").read_text().splitlines()]
    check(len(pins) == 200, "speech pins")
    report = dict(source=expected, checks="full replay" if binary else "measurements only")
    for kind, start in [("synthetic", 0), ("speech", 200)]:
        items = receipt["cases"][start:start+200]
        for i, item in enumerate(items):
            case(root, item, i, kind, pins, binary)
        report[kind] = summary([row["result"] for row in items])
    report["controls"] = check_controls(root, receipt, binary)
    for kind in ("synthetic", "speech"):
        check(report[kind]["matched"] == 200, "matched pitch coverage")
    check(report["synthetic"]["p95_pitch_pct"] < 1, "synthetic pitch")
    check(max(report["synthetic"]["median_formant_hz"]) < 100, "synthetic resonance")
    report["sessions"] = [session(root, item, block, binary) for item, block in
                          zip(receipt["sessions"], [64,128,256,512,1024], strict=True)]
    return report


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("root", type=Path)
    parser.add_argument("--binary", type=Path)
    parser.add_argument("--source", default=None)
    args = parser.parse_args()
    expected = revision()
    check(not run(["git", "-C", ROOT, "status", "--porcelain", "--untracked-files=no"]), "dirty checkout")
    if args.source:
        check(expected == args.source, "wrong checkout")
    print(json.dumps(verify(args.root, args.binary, expected), indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
