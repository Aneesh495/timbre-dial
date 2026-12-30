"""Prepare a native draft from a clean, pushed tag and a local speech archive."""
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile

ROOT = Path(__file__).resolve().parents[1]
REPO = "Aneesh495/timbre-dial"


def run(*cmd, capture=False):
    result = subprocess.run(cmd, cwd=ROOT, text=True, check=True,
                            stdout=subprocess.PIPE if capture else None)
    return result.stdout.strip() if capture else None


def sha(path):
    with path.open("rb") as src:
        return hashlib.file_digest(src, "sha256").hexdigest()


def require(expression, message):
    if not expression:
        raise ValueError(message)


def preflight(tag, stage):
    require(re.fullmatch(r"v0\.1\.0-rc\.\d+", tag), "preview tags only")
    require(platform.system() == "Darwin" and platform.machine() == "arm64", "Apple Silicon build")
    require(not run("git", "status", "--porcelain", capture=True), "dirty checkout")
    require(run("git", "remote", "get-url", "origin", capture=True).removesuffix(".git") == f"https://github.com/{REPO}",
            "wrong remote")
    revision = run("git", "rev-parse", "HEAD", capture=True)
    require(run("git", "rev-parse", tag + "^{commit}", capture=True) == revision, "tag mismatch")
    ref = run("git", "ls-remote", "origin", f"refs/tags/{tag}", capture=True)
    require(ref.split()[0] == revision, "remote tag mismatch")
    if os.environ.get("GITHUB_ACTIONS") == "true":
        require(os.environ.get("GITHUB_REPOSITORY") == REPO, "wrong workflow repository")
    else:
        require(run("gh", "api", "user", "--jq", ".login", capture=True) == "Aneesh495", "wrong owner")
    require(run("gh", "api", "repos/" + REPO, "--jq", ".visibility", capture=True) == "public", "visibility")
    require(stage.parent.is_dir() and not stage.exists(), "use a fresh staging directory")
    require(shutil.disk_usage(stage.parent).used < 398000000000, "insufficient storage budget")
    stage.mkdir(mode=0o700)
    return revision


def package(stage, build, assets):
    bundle = stage / "Timbre"
    bundle.mkdir()
    for name in ["Timbre Dial.app", "TimbreDial.clap"]:
        path = bundle / name
        shutil.copytree(build / name, path)
        run("codesign", "--force", "--sign", "-", path)
        run("codesign", "--verify", "--strict", path)
    for name in ["timbre", "session", "host", "hotplug", "acoustic"]:
        shutil.copy2(build / name, bundle / name)
    for name in ["README.md", "LICENSE"]:
        shutil.copy2(ROOT / name, bundle / name)
    shutil.copytree(ROOT / "presets", bundle / "presets")
    shutil.copy2(build / "_deps/clap-src/LICENSE", bundle / "CLAP-LICENSE.txt")
    prefix = Path(run("brew", "--prefix", "portaudio", capture=True))
    shutil.copy2(prefix / "LICENSE.txt", bundle / "PortAudio-LICENSE.txt")
    run("ditto", "-c", "-k", "--keepParent", bundle, assets / "Timbre-macos-arm64.zip")


def smoke(assets, path):
    run("ditto", "-x", "-k", assets / "Timbre-macos-arm64.zip", path)
    bundle = path / "Timbre"
    binary = bundle / "timbre"
    run(sys.executable, "tests/cli.py", binary)
    run(bundle / "host", bundle / "TimbreDial.clap/Contents/MacOS/TimbreDial")
    app = bundle / "Timbre Dial.app/Contents/MacOS/Timbre Dial"
    run(app, "--exercise", path / "gui.wav")
    run(binary, "demo", path / "cli.wav", "--preset", "Glass", "--pitch", "3")
    require(sha(path / "gui.wav") == sha(path / "cli.wav"), "GUI output mismatch")
    return binary


def notes(assets, revision, report):
    a, b = report["synthetic"], report["speech"]
    s = report["sessions"]
    text = f"""# Timbre Dial preview

Source {revision}

The macOS arm64 bundle contains the AppKit monitor, the CLI, a stereo CLAP plugin and the host and callback test binaries. This build targets macOS {platform.mac_ver()[0]}. The app and plugin use ad hoc signatures without notarization.

The offline campaign measured {a['count']} synthetic phrases and {b['count']} licensed LibriSpeech phrases. Median relative pitch error was {a['median_pitch_pct']:.4f}% on the synthetic set and {b['median_pitch_pct']:.3f}% against input estimates on speech. Median absolute synthetic resonance errors were {a['median_formant_hz'][0]:.0f} and {a['median_formant_hz'][1]:.0f} Hz.

The 180-second tempo test returned {report['controls']['long_frames']:,} frames. Dry identity passed. The five simulated sessions processed {sum(row['frames'] for row in s):,} frames over {sum(row['callbacks'] for row in s):,} callbacks with {sum(row['deadline_misses'] for row in s)} internal deadline misses. These are in-memory callback tests.

Local CoreAudio evidence covers 11,269 physical callbacks, nine virtual loopback probes and three private endpoint removal trials. The 256-frame virtual round trip measured 16 ms. The independent acoustic probe accepted three of five quiet trials at 256 frames with a median of 131.91 ms. One 128-frame trial measured 137.31 ms. The 512-frame trials were inconclusive. The external CLAP validator passed 33 tests and skipped 11. The [upstream reference host](https://github.com/{REPO}/actions/runs/52808286584) reproduced an automation failure in rc.2 and verified the port-zero event fix in the new source. See [device results](https://github.com/{REPO}/blob/{revision}/docs/device.md) for the local build hashes and measurement limits.

Open work includes physical cable unplug, listener ratings, third-party DAW checks and the flagship source and history floors. See [acceptance](https://github.com/{REPO}/blob/{revision}/docs/acceptance.md) and [replay](https://github.com/{REPO}/blob/{revision}/docs/evidence.md).

Extract the evidence archive, check out the exact revision and run the verifier with the distributed renderer. The evidence contains CC BY 4.0 speech from LibriSpeech ASR, © 2014 Vassil Panayotov. See the included license.
"""
    (assets / "RELEASE.md").write_text(text)


def main(tag, archive, stage):
    revision = preflight(tag, stage)
    assets = stage / "assets"
    assets.mkdir()
    build = stage / "build"
    run("make", "test", f"BUILD={build}", f"PY={sys.executable}")
    package(stage, build, assets)
    binary = smoke(assets, stage / "install")
    capture = stage / "evidence"
    run(sys.executable, "research/campaign.py", archive, capture, "--binary", binary)
    report = json.loads(run(sys.executable, "research/verify.py", capture,
                            "--binary", binary, "--source", revision, capture=True))
    run(sys.executable, "research/negative.py", capture)
    run(sys.executable, "research/device.py", "research/results/device.json")
    run(sys.executable, "research/acoustic.py", "--verify", "research/results/acoustic.json")
    run(sys.executable, "research/plots.py", capture, assets / "spectrogram.png")
    (assets / "summary.json").write_text(json.dumps(report, indent=2))
    with tarfile.open(archive) as source, tarfile.open(assets / "evidence.tar.gz", "w:gz", compresslevel=4) as out:
        out.add(capture, arcname="evidence")
        out.add(ROOT / "research/results", arcname="device-results")
        license_info = source.getmember("LibriSpeech/LICENSE.TXT")
        out.addfile(license_info, source.extractfile(license_info))
    with tempfile.TemporaryDirectory(dir=stage) as temp:
        run("tar", "-xzf", assets / "evidence.tar.gz", "-C", temp)
        require(sha(Path(temp) / "evidence/receipt.json") == sha(capture / "receipt.json"), "archive")
    notes(assets, revision, report)
    lines = [f"{sha(f)}  {f.name}" for f in sorted(assets.iterdir())]
    (assets / "SHA256SUMS").write_text("\n".join(lines) + "\n")
    print("Verified native build", revision, flush=True)


if __name__ == "__main__":
    if len(sys.argv) != 4 or not all(sys.argv[1:]):
        raise SystemExit("make release TAG=v0.1.0-rc.1 ARCHIVE=... STAGE=...")
    main(sys.argv[1], Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve())
