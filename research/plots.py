"""Spectrogram comparison of the exact saved source and transforms."""
import sys
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw
from scipy.io import wavfile
from scipy.signal import stft


def plot(root, path):
    canvas = Image.new("RGB", (1080, 940), "#14191f")
    draw = ImageDraw.Draw(canvas)
    draw.text((32, 25), "Timbre Dial     /     Matched vowel    •    48 kHz    •    1 second", fill="white", font_size=23)
    for i, (name, title) in enumerate([
        ("vowel", "Input"), ("lift", "Pitch +4 st"), ("shape", "Formant +4 st"),
        ("whisper", "Whisper"), ("grains", "Grains +4 st")
    ]):
        rate, x = wavfile.read(root / (name + ".wav"))
        _, _, data = stft(x, rate, nperseg=1024, noverlap=896)
        db = 20 * np.log10(abs(data[:129]) + 1e-10)
        values = np.clip((db[::-1] + 85) / 70, 0, 1)
        lut = np.array([[15, 23, 39], [31, 99, 114], [50, 212, 174], [255, 220, 122]])
        rgb = np.stack([np.interp(values, np.linspace(0, 1, 4), channel) for channel in lut.T], axis=-1)
        image = Image.fromarray(rgb.astype("uint8")).resize((870, 151))
        y = 82 + i * 166
        canvas.paste(image, (175, y))
        draw.text((24, y + 63), title, fill="#e2fffc", font_size=17)
        for hz in [0, 3000, 6000]:
            draw.text((125, y + 139 - hz / 6000 * 139), str(hz), fill="#bbbfc8", font_size=13)
    draw.text((175, 912), "0 s", fill="#bec8d4", font_size=15)
    draw.text((550, 912), "Frequency in Hz    •    −85 to −15 dB", fill="#bec8d4", font_size=15)
    draw.text((1025, 912), "1 s", fill="#bec8d4", font_size=15)
    canvas.save(path)


if __name__ == "__main__":
    plot(Path(sys.argv[1]), sys.argv[2])
