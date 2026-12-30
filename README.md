# Timbre Dial

A voice processor for live monitoring and offline WAVs. Raise pitch while holding the spectral envelope steady, change the formants independently, or move from a pitched voice into a whisper. The native macOS app, CLI and stereo CLAP effect share the same C++20 engine.

[Download preview](https://github.com/Aneesh495/timbre-dial/releases) · [Operator guide](docs/operation.md) · [Measurement and replay](docs/evidence.md) · [Open gates](docs/acceptance.md)

![Shared signal path](docs/diagrams/01-signal.png)

## Try it without a microphone

Use the [release](https://github.com/Aneesh495/timbre-dial/releases) or build from source. The Apple Silicon package includes Timbre Dial.app, the CLAP bundle, the CLI and the test host. It uses ad hoc signing. The release notes list the minimum macOS version. The Linux x86-64 package requires the PortAudio runtime and includes the CLI and plugin.

```sh
./timbre demo vowel.wav
./timbre render vowel.wav lower.wav --pitch -4 --formant 2 --mix 0.85
./timbre render vowel.wav arc.wav --profile presets/arc.dial --tempo 0.85
```

The demo generates an original synthetic vowel. The app opens with input off. Pick a preset and choose Process WAV to export a file. Use only recordings you have permission to process.

## Build

Use CMake 3.20 or newer, a C++20 compiler, Python 3 and PortAudio. Install `portaudio` with Homebrew on macOS or `portaudio19-dev` on Debian and Ubuntu. The build downloads and checks the pinned CLAP 1.2.11 headers. Set `-DTIMBRE_CLAP=OFF` to skip the plugin.

```sh
make test
make demo
build/timbre presets
build/timbre devices
```

On macOS run `open "build/Timbre Dial.app"`. The executable is `build/timbre`. The [operator guide](docs/operation.md) covers route selection, monitoring, hotkeys, recording, the plugin and common errors.

## Live input

Choose the source and destination, arm input and press Start. The app requests microphone access only at that point. Recording has its own switch and indicator. The CLI requires explicit endpoint IDs and `--arm yes`. Use headphones to prevent feedback.

The visualizer displays input pitch and confidence, a 64-band spectrum, output level, sample count, host timestamp difference, late callbacks and dropouts. A lost device stops the stream. Refresh the list before rearming.

## What the engine does

A sine window and a quarter-window hop drive a phase-locked vocoder. Each spectral peak owns a region of neighboring bins. Its phase advances at the requested pitch while the local lobe retains its phase relationships. A smoothed and warped envelope supplies a bounded gain correction. The Grains preset provides a time-domain comparison.

The dry branch shares the wet delay. At 48 kHz this is 1024 samples, about 21.33 ms of DSP latency. Actual round-trip delay depends on the interface and buffers. Live tempo stays at unity. Offline tempo maps output positions to source positions directly to avoid accumulating frame rounding errors.

[Four walkthroughs](docs/walkthroughs.md) · [Decision records and editable diagrams](docs/README.md)

## Evidence and limits

The preview includes 200 synthetic phrases and 200 licensed LibriSpeech recordings, paired WAVs, independent measurements, five simulated callback sessions and a 180-second timing test. The release summary reports the exact run. Use `make acceptance` with the source archive and `make verify` to repeat the campaign. The [evidence guide](docs/evidence.md) explains the difference between known synthetic targets and input-relative speech estimates.

The tests exercise an in-repo CLAP host. The [device study](docs/device.md) covers a 60-second physical stream, nine virtual round trips and three private endpoint removal trials. The independent acoustic probe measured a 131.91 ms median on the built-in speaker and microphone at 256 frames. Three of five quiet trials passed. A 128-frame trial returned 137.31 ms. One 512-frame trial returned 159.35 ms, followed by four start or completion timeouts. Cable unplug, listening scores and DAW integration remain open. Hot signals encounter a sample ceiling. Sparse harmonics can shift a measured formant even when the formant dial is centered.

## References

- [YIN pitch estimator](https://doi.org/10.1121/1.1458024)
- [Spectral Audio Signal Processing](https://ccrma.stanford.edu/~jos/sasp/)
- [PortAudio V19 API](https://portaudio.com/docs/v19-doxydocs/portaudio_8h.html)
- [CLAP 1.2.11](https://github.com/free-audio/clap/tree/e0657772aac32bb40ab383d9bc2e342ee77aab6a)
- [LibriSpeech ASR](https://www.openslr.org/12/)

The source is MIT licensed. The evidence contains CC BY 4.0 speech with attribution and the original corpus license.
