"""Exercise only the installed CLI and public WAV/profile formats."""
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

binary = str(Path(sys.argv[1]).resolve())


def call(*args, error=0):
    result = subprocess.run([binary, *args], capture_output=True, text=True, timeout=10)
    if result.returncode != error:
        raise RuntimeError(result.stderr)
    return result.stdout


def expect(ok, label):
    if not ok:
        raise RuntimeError(label)


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    a, b, c = [root / (key + ".wav") for key in "abc"]
    preset = root / "saved.dial"
    call("profile", preset, "--preset", "Copper", "--gain", "-4")
    call("demo", a, "--profile", preset)
    call("demo", b, "--preset", "Copper", "--gain", "-4")
    expect(a.read_bytes() == b.read_bytes(), "profile round trip")
    call("demo", a, error=3)
    expect(a.read_bytes() == b.read_bytes(), "atomic no-clobber")
    call("render", a, c, "--bypass", "1")
    expect(a.read_bytes() == c.read_bytes(), "identity")
    call("monitor", "0", "1", "--arm", "no", error=2)
    call("loopback", "0", "1", "--arm", "no", error=2)
    for error in ["timbre 2", "timbre 1\ngain nan", "timbre 1\npitch 0\npitch 2",
                  "timbre 1\nat pitch 1 1\nat pitch 1 0", "timbre 1\ntempo 0"]:
        preset.write_text(error)
        call("render", a, root / "bad.wav", "--profile", preset, error=2)
        expect(not (root / "bad.wav").exists(), "invalid profile rollback")
    c.write_bytes(a.read_bytes()[:-1])
    call("render", c, root / "bad.wav", error=3)
    values = [(1000, -2000), (1200, 3500)] * 1000
    samples = b"".join(struct.pack("<hh", *pair) for pair in values)
    a.write_bytes(struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", len(samples)+36, b"WAVE",
        b"fmt ", 16, 1, 2, 16000, 64000, 4, 16, b"data", len(samples)) + samples)
    result = json.loads(call("render", a, root / "stereo.wav", "--bypass", "1"))
    expect(result["frames"] == len(values) and result["channels"] == 2, "stereo frame layout")
    decoded = list(struct.iter_unpack("<ff", (root / "stereo.wav").read_bytes()[44:]))
    expect(decoded == [(x/32768, y/32768) for x, y in values], "channel separation")
    result = json.loads(call("render", a, root / "resampled.wav", "--rate", "48000"))
    expect(result["frames"] == 6000, "resampling length")
    print("CLI checks passed")
