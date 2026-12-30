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
    result["accepted"] = bool(np.ptp(peaks) <= 3 and maxima.min() > max(1e-7, 5*controls, 10*np.median(signals)))
    if result["accepted"]:
        result["roundtrip_ms"] = float(np.median(peaks) / RATE * 1000)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--arm", required=True, choices=["yes"])
    parser.add_argument("--block", type=int, default=256, choices=[128,256,512])
    parser.add_argument("--binary", default=Path("build/acoustic"), type=Path)
    args = parser.parse_args()
    print(json.dumps(measure(args.binary, args.block), indent=2))
