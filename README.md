# Timbre Dial

A voice processor with a shared C++ engine for live monitoring and file rendering. This first slice renders a synthetic vowel with a four-semitone pitch shift.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
build/timbre demo vowel.wav
```

The phase vocoder moves spectral peaks and locks adjacent bins to their phase. A separate envelope adjusts resonance. The dry path delays by one window to align with the processed signal.
