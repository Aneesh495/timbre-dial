# Measurement and replay

## Inputs

The [fixture generator](../research/fixtures.py) creates 200 one-second signals with known excitation, resonances, consonant noise, attack and a short reflection. The independent analysis uses the stationary region for synthetic pitch and resonance. It also reads 200 licensed utterances of 1.5 to 4 seconds in archive order, retaining the [source digests](../research/test-clean.sha256). These are two distinct groups. The corpus does not provide labeled pitch or formant values.

Speech is from LibriSpeech ASR, © 2014 Vassil Panayotov, distributed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). The source is the [OpenSLR 12 test-clean archive](https://www.openslr.org/12/). The evidence contains the original selected FLACs, decoded and sometimes resampled WAVs, and processed output WAVs. The redistribution includes the corpus license. The synthetic examples are original.

The archive is 346,663,984 bytes. SHA-256 is `39fde525e59672dc6d1551919b1478f724438a95aa55f874b576be21967e6c23`. Use a clean checkout and an empty destination.

```sh
python3 -m pip install -r research/requirements.txt
curl -fL --max-filesize 347000000 -o ../test-clean.tar.gz https://openslr.trmal.net/resources/12/test-clean.tar.gz
make acceptance
make verify
```

The campaign requires Python 3.14, FLAC and the locked packages. It records the source SHA, binary hash, Python versions and platform. Keep the archive outside the checkout. A typical run needs about 250 MiB for the evidence plus the source archive. Allow additional space for a clean build and a replay.

## What gets measured

- The independent [analysis](../research/measure.py) uses normalized autocorrelation on 65 ms windows and interpolates the first strong peak. Report the median absolute relative error per utterance over matched windows. The collection median and p95 use those utterance medians. Missing estimates are counted separately.
- The first two resonance proxies are maxima of the smoothed spectrum in 280 to 1050 Hz and 1100 to 2900 Hz. Targets are the synthetic center frequencies or the measured input peaks, scaled by the requested formant ratio. These broad peaks can be ambiguous. A scalar error does not describe the whole envelope.
- Gain is the ratio of output to input RMS in dB. Frame counts come from the saved WAVs. The 180-second test uses an exact expected length of 2,532,982 samples. This checks clock rounding. Local alignment of every phoneme needs a separate study.
- Dry identity is a sample equality test. Clear passband error uses a sweep with the edge windows removed. The separate pitch-only and formant-only controls share the same source. Review the saved spectrum and each WAV in the evidence.
- The [simulator](../tests/session.cpp) calls the production monitor with in-memory input, bypass and preset transitions. Its five four-second runs use different block sizes. The CSV includes actual callback execution times, counters and peak values. These measurements exclude device scheduling and I/O. The simulator cannot measure hardware dropouts or round-trip delay.

## Verification

`receipt.json` binds case order, render options, inputs, outputs, measured values and the source revision. Use `python3 research/verify.py PATH --binary PATH_TO_TIMBRE` with the shipped renderer and its sibling `session` to re-render all cases. Without the binary the verifier recomputes measurements from captured audio. Exact sample comparisons require the shipped executable and matching numerical libraries. A fresh build can differ at the last bit.

The [negative controls](../research/negative.py) exercise changed origin and source, truncated data, an altered signal, a substituted preset and a changed callback count. They recompute file hashes when changing artifacts. The release manifest separately authenticates the captured receipt.

## Listening protocol

Recruit listeners who opt in. Keep the key away from the reviewer. Use the same headphones and a quiet room for each session. Randomize the A/B order, level-match the pair and ask for two ratings per clip. Naturalness ranges from 1 for highly artificial to 5 for natural. Intelligibility ranges from 1 for no recognizable words to 5 for every word understood. Record any listening limitations. A failed or skipped trial should stay visible in the report.

```sh
python3 research/listen.py trial --evidence evidence --consent
python3 research/listen.py trial --consent
```

Fill in the scores between the two commands. The second command reveals the assignments. The trial generator does not collect ratings or send audio anywhere. A generated pair is a stimulus, not a listening result.
