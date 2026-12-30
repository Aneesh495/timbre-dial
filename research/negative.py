"""Rebind the artifact hashes after each semantic mutation."""
import copy
import json
import sys
import tempfile
from pathlib import Path
from scipy.io import wavfile

from fixtures import sha
from verify import case, metadata, session


def reject(operation, text):
    try:
        operation()
    except ValueError as error:
        if text in str(error):
            print("rejected", text)
            return
        raise
    raise RuntimeError("accepted changed evidence: " + text)


def test(root):
    raw = json.loads((root / "receipt.json").read_text())
    source = raw["source"]
    for key, change, error in [("microphone", True, "capture origin"),
                               ("source", "0"*40, "source SHA")]:
        bad = copy.deepcopy(raw)
        bad[key] = change
        reject(lambda: metadata(bad, source), error)
    with tempfile.TemporaryDirectory() as folder:
        tmp = Path(folder)
        (tmp / "synthetic").mkdir()
        for key in ["000.wav", "000-out.wav"]:
            path = tmp / "synthetic" / key
            path.write_bytes((root / "synthetic" / key).read_bytes())
        target = tmp / "synthetic/000-out.wav"
        rate, samples = wavfile.read(target)
        for data, error in [(samples[:-1], "incorrect output frames"), (-samples * .9, "recomputed measurements")]:
            bad = copy.deepcopy(raw)
            wavfile.write(target, rate, data)
            bad["hashes"]["synthetic/000-out.wav"] = sha(target)
            bad["cases"][0]["result"]["frames"] = len(data)
            reject(lambda: case(tmp, bad["cases"][0], 0, "synthetic", [], None), error)
        for name in ["session.wav", "switch-64.wav", "switch-64.wav.csv"]:
            (tmp / name).write_bytes((root / name).read_bytes())
        log = tmp / "switch-64.wav.csv"
        original = log.read_text()
        for old, new, error in [("Whisper", "Circuit", "substituted preset"),
                                ("64,64,", "64,63,", "callback clock")]:
            bad = copy.deepcopy(raw)
            log.write_text(original.replace(old, new, 1))
            bad["hashes"][log.name] = sha(log)
            reject(lambda: session(tmp, bad["sessions"][0], 64, None), error)


if __name__ == "__main__":
    test(Path(sys.argv[1]))
