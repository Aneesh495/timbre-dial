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
    if any(not 0 <= p <= 7200 or type(p) is not int for p in peaks):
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
        if row["method"] != "repeated chirp" or row["frames"] != row["callbacks"] * row["block"] or \
                not (PULSES + 2) * PERIOD <= row["frames"] < (PULSES + 2) * PERIOD + row["block"] or \
                row["misses"] or row["dropouts"]:
            raise ValueError("invalid callback data")
        latency = estimate(row)
        if row["accepted"] != (latency is not None) or row.get("roundtrip_ms") != latency:
            raise ValueError("inconsistent acoustic result")
        if latency is not None:
            accepted.append(latency)
    return dict(accepted_ms=accepted, median_ms=float(np.median(accepted)) if accepted else None,
                rejected=len(receipt["trials"]) - len(accepted))


def measure(binary, block):
    result = subprocess.run([binary, "--arm", "yes", "1", "2", str(block)], capture_output=True, timeout=10)
    if result.returncode:
        raise RuntimeError(result.stderr.decode())
    frames, calls, host, late, dropouts = map(float, result.stderr.split())
    data = np.frombuffer(result.stdout, dtype=np.float32).astype(np.float64)
    if len(data) != WIDTH + (PULSES+2)*PERIOD or not np.isfinite(data).all():
        raise ValueError("invalid sample count")
    probe, capture = data[:WIDTH], data[WIDTH:]
    band = butter(4, (550, 3500), fs=RATE, btype="bandpass", output="sos")
    x = sosfiltfilt(band, capture)
    # Only the first 150 ms of possible return delay is considered.
    scores = []
    for i in range(PULSES+2):
        frame = x[i*PERIOD:(i+1)*PERIOD]
        values = abs(correlate(frame, probe, mode="valid", method="fft"))[:7201]
        scores.append(values / np.dot(probe, probe))
    controls = np.max([scores[0], scores[-1]])
    signals = np.array(scores[1:-1])
    maxima = signals.max(axis=1)
    peaks = signals.argmax(axis=1)
    if int(frames) != int(calls) * block or int(frames) < (PULSES + 2) * PERIOD or late or dropouts:
        raise ValueError("invalid callback counters")
    result = dict(block=block, frames=int(frames), callbacks=int(calls), host_ms=host,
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
    parser.add_argument("--block", type=int, default=256, choices=[128,256,512])
    parser.add_argument("--binary", default=Path("build/acoustic"), type=Path)
    args = parser.parse_args()
    result = verify(json.loads(args.verify.read_text())) if args.verify else measure(args.binary, args.block)
    print(json.dumps(result, indent=2))
