"""Independent acoustic correlation. Raw captures stay inside the subprocess pipe and RAM."""
import argparse
import json
import subprocess
from pathlib import Path

import numpy as np
from scipy.signal import correlate, butter, sosfiltfilt

RATE = 48000
WIDTH = 4800
PERIOD = 24000
PULSES = 4


def estimate(row):
    peaks = row["lag_frames"]
    gains = row["peak_gain"]
    if len(gains) != PULSES or len(peaks) != PULSES:
        raise ValueError("wrong pulse count")
    limit = row.get("max_lag", 7200)
    if limit not in (7200, 14400) or any(not 0 <= p <= limit or type(p) is not int for p in peaks):
        raise ValueError("invalid lag")
    if not all(np.isfinite(x) and x >= 0 for x in [*gains, row["silence_peak"], row["noise_floor"]]):
        raise ValueError("invalid correlation")
    margin = max(1e-7, 5 * row["silence_peak"], 10 * row["noise_floor"])
    if np.ptp(peaks) <= 3 and min(gains) > margin:
        return float(np.median(peaks) / RATE * 1000)
    return None


def verify(receipt):
    if receipt["sample_rate"] != RATE or receipt["stored_audio"] is not False:
        raise ValueError("invalid capture metadata")
    accepted = []
    for row in receipt["trials"]:
        if row["method"] == "timbre loopback":
            if row["status"] != 3 or row["error"] != "io: no reliable loopback correlation":
                raise ValueError("unexpected CLI outcome")
            continue
        if row.get("error") in ("probe timed out after 10 seconds", "probe timed out at starting"):
            if row.get("accepted") is not False or "roundtrip_ms" in row:
                raise ValueError("timeout reported as a measurement")
            continue
        if row["method"] != "repeated chirp" or row["frames"] != row["callbacks"] * row["block"] or \
                not (PULSES + 2) * PERIOD <= row["frames"] < (PULSES + 2) * PERIOD + row["block"] or \
                row["misses"] or row["dropouts"]:
            raise ValueError("invalid callback data")
        latency = estimate(row)
        if row["accepted"] != (latency is not None) or row.get("roundtrip_ms") != latency:
            raise ValueError("inconsistent acoustic result")
        if latency is not None:
            accepted.append(latency)
    medians = {}
    for block in (128, 256, 512):
        values = [r["roundtrip_ms"] for r in receipt["trials"] if r["block"] == block and r.get("accepted")]
        if values:
            medians[block] = float(np.median(values))
    return dict(accepted_ms=accepted, median_ms_by_block=medians,
                rejected=len(receipt["trials"]) - len(accepted))


def measure(binary, block, peak=.025):
    import re
    settings = subprocess.check_output(["osascript", "-e", "get volume settings"], text=True)
    level = int(re.search(r"output volume:(\d+)", settings)[1])
    if "output muted:false" not in settings or level == 0 or (level > 25 and peak > .025):
        raise ValueError("output muted or speaker level too high for requested chirp")
    max_lag = 14400 if block == 512 else 7200
    try:
        result = subprocess.run([binary, "--arm", "yes", "1", "2", str(block), str(peak)],
                                capture_output=True, timeout=10)
    except subprocess.TimeoutExpired as error:
        stage = (error.stderr or b"").decode().splitlines()
        raise RuntimeError("probe timed out at " + (stage[-1] if stage else "startup")) from None
    if result.returncode:
        raise RuntimeError(result.stderr.decode())
    frames, calls, host, late, dropouts = map(float, result.stderr.splitlines()[-1].split())
    data = np.frombuffer(result.stdout, dtype=np.float32).astype(np.float64)
    if len(data) != WIDTH + (PULSES+2)*PERIOD or not np.isfinite(data).all():
        raise ValueError("invalid sample count")
    probe, capture = data[:WIDTH], data[WIDTH:]
    band = butter(4, (550, 3500), fs=RATE, btype="bandpass", output="sos")
    x = sosfiltfilt(band, capture)
    # Allow a longer return window for the larger host buffer.
    scores = []
    for i in range(PULSES+2):
        frame = x[i*PERIOD:(i+1)*PERIOD]
        values = abs(correlate(frame, probe, mode="valid", method="fft"))[:max_lag+1]
        scores.append(values / np.dot(probe, probe))
    controls = np.max([scores[0], scores[-1]])
    signals = np.array(scores[1:-1])
    maxima = signals.max(axis=1)
    peaks = signals.argmax(axis=1)
    if int(frames) != int(calls) * block or int(frames) < (PULSES + 2) * PERIOD or late or dropouts:
        raise ValueError("invalid callback counters")
    result = dict(block=block, peak=peak, max_lag=max_lag, output_level=level, frames=int(frames), callbacks=int(calls), host_ms=host,
                  misses=int(late), dropouts=int(dropouts), lag_frames=peaks.tolist(),
                  peak_gain=maxima.tolist(), silence_peak=float(controls),
                  noise_floor=float(np.median(signals)), input_rms=float(np.sqrt(np.mean(capture**2))))
    latency = estimate(result)
    result["accepted"] = latency is not None
    if latency is not None:
        result["roundtrip_ms"] = latency
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--arm", choices=["yes"])
    mode.add_argument("--verify", type=Path)
    parser.add_argument("--peak", type=float, default=.025)
    parser.add_argument("--block", type=int, default=256, choices=[128,256,512])
    parser.add_argument("--binary", default=Path("build/acoustic"), type=Path)
    args = parser.parse_args()
    result = verify(json.loads(args.verify.read_text())) if args.verify else measure(args.binary, args.block, args.peak)
    print(json.dumps(result, indent=2))
