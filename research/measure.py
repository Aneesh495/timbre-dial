"""Analysis independent of the C++ tracking, phase and envelope code."""
import numpy as np
from scipy.signal import correlate, find_peaks
from scipy.ndimage import gaussian_filter1d


def pitch(x, rate):
    x = x.astype("float64")
    x -= x.mean()
    if np.std(x) < .003:
        return None
    a = correlate(x, x, method="fft")[len(x)-1:]
    a = a / np.maximum(1e-12, a[0] * (1 - np.arange(len(a)) / len(a)))
    lo, hi = rate // 500, rate // 75
    peaks = find_peaks(a[lo:hi])[0] + lo
    if not len(peaks) or a[peaks].max() < .45:
        return None
    k = peaks[a[peaks] >= .92 * a[peaks].max()][0]
    offset = .5 * (a[k-1] - a[k+1]) / (a[k-1] + a[k+1] - 2*a[k])
    return float(rate / (k + offset))


def formants(x, rate):
    # Two broad resonance peaks. These are proxies for unlabeled speech.
    factor = max(1, int(np.ceil(len(x) / rate)))
    power = abs(np.fft.rfft(x * np.hanning(len(x)), n=rate*factor)[::factor])**2
    smooth = gaussian_filter1d(power[:3400], 92)
    return [int(np.argmax(smooth[a:b]) + a) for a, b in [(280, 1050), (1100, 2900)]]


def rms(x):
    return float(np.sqrt(np.mean(x.astype("float64")**2)))


def measure(x, y, config, truth):
    rate = config["rate"]
    tempo = config["tempo"]
    ratio = 2**(config["pitch"] / 12)
    shape = 2**(config["formant"] / 12)
    if len(y) != round(len(x) / tempo) or y.ndim != 1 or not np.isfinite(y).all():
        raise ValueError("incorrect output frames, layout or finite range")
    peak = float(np.max(abs(y)))
    if peak > .980001:
        raise ValueError("output ceiling")
    width = int(.065 * rate)
    pairs = []
    for center in np.arange(.24, .61, .06) if truth else np.arange(.1, len(x)/rate-.1, .1):
        a, b = round(center * rate), round(center * rate / tempo)
        f = pitch(x[a-width//2:a+width//2], rate)
        g = pitch(y[b-width//2:b+width//2], rate)
        if f and g:
            pairs.append([f, g, 100 * abs(g / ((truth[0] if truth else f) * ratio) - 1)])
    a = round(.26 * rate) if truth else 0
    b = round(.60 * rate) if truth else len(x)
    source = formants(x[a:b], rate)
    target = formants(y[round(a/tempo):round(b/tempo)], rate)
    expected = np.array(truth[1:] if truth else source) * shape
    return dict(frames=len(y), peak=peak, gain_db=20*np.log10(max(1e-12, rms(y))/max(1e-12, rms(x))),
                matched=len(pairs), pitch_pct=float(np.median(np.array(pairs)[:,2])) if pairs else None,
                f0_in=float(np.median(np.array(pairs)[:,0])) if pairs else None,
                f0_out=float(np.median(np.array(pairs)[:,1])) if pairs else None,
                formants_in=source, formants_out=target,
                formant_error_hz=[float(v) for v in abs(expected - target)],
                max_step=float(np.max(abs(np.diff(y)))))
