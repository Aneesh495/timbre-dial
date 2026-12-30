# Session and file operation

## Controls

Pitch, formant and harmony interval use semitones. Resonance adds a broad boost or cut near 1250 Hz. Breath randomizes the spectral phase. Robot replaces spectral detail with a 112 Hz carrier and its harmonics. Harmony adds a second voice. Double adds a slightly detuned copy. Drive saturates the output. Gate follows the dry signal with a fast opening and slower release. De-ess attenuates the upper band. Transient blends the source back during rapid spectral change. Mix blends with the delayed dry signal.

The Grains comparator uses centered, overlapping, resampled grains. It supports pitch, mix and post effects at unit tempo. Select a spectral preset for formants, breath, harmony or robot processing. File tempo is a speed factor. A value of 1.25 produces 80% of the original duration.

The presets are Clear, Copper, Glass, Whisper, Circuit, Choir, Lift and Grains. Command plus 1 through 8 selects them in that order. Command plus B toggles bypass. Command plus L opens lanes. Command plus Return starts an armed route or stops a running one. Command plus E exports audio. Command plus O and S load and save a profile.

## Input and output

1. Use headphones and select the input and destination. Check IDs with `timbre devices`. A virtual device is an explicit destination. Its downstream routing depends on the installed driver.
2. Select a common rate with `timbre formats IN_ID OUT_ID`. Start with 48 kHz and 256 frames. Stereo requires two input channels. The app selects up to two output channels.
3. Arm the input and press Start. Grant mic access if prompted. The live indicator is red. Recording requires a new output path and a separate checkbox. Without recording, no input or output file is saved.
4. Stop before changing routes. If a device disappears or the clock stops, the app closes the stream. Refresh, check the endpoints and arm again. A failed recording is discarded.
5. If the CPU misses deadlines, try a larger buffer and disable extra voices. A dropout stops the session. The displayed host delay is the difference between the host's ADC and DAC timestamps. Add the DSP delay for an estimate of the processed path.

The CLI monitors for 10 seconds by default. The duration range is 1 through 60 seconds. Press Ctrl+C to request a ramped stop.

```sh
build/timbre monitor 1 2 --arm yes --preset Copper --seconds 5
build/timbre monitor 1 2 --arm yes --switch-demo yes --seconds 5 --record trial.wav
```

Replace the example IDs with the selected pair. The demo starts on Lift, then queues Whisper, Bypass and Choir after successive seconds. A recording contains the routed output. The probe below requires a local physical or virtual loopback path and produces a short low-level chirp. It measures a raw host round trip without the voice engine.

```sh
build/timbre loopback 1 2 --arm yes --rate 48000 --block 256
```

A missing correlation is an error. The probe does not write the input to disk. An acoustic path includes propagation and room reflections. Record the chosen path and buffer size alongside the result.

## Files and recovery

Use ordinary RIFF WAV files with signed PCM16, PCM24, PCM32 or IEEE float32. The reader supports one or two channels, 8 to 96 kHz and at most 48 million interleaved samples. Float inputs must be finite and within ±1. Output is float32. The file ceiling is ±0.98 and the live ceiling is ±0.9. Bypass is exact below the applicable ceiling after the initial delay. These bounds are sample peaks.

CLI exit code 2 means invalid arguments or settings. Code 3 covers I/O and runtime errors. Use a fresh destination on a local filesystem that supports hard links. An interrupted process may leave an unpublished temporary sibling. Inspect that file before removing it.

Profiles start with `timbre 1`. Read [arc.dial](../presets/arc.dial) for a working example. One key and value per line set the base controls. An automation row has four fields such as `at pitch 1.5 -2`. Times strictly increase within each lane. The base value applies until the first point. Interpolation is linear and the final value holds. Each lane accepts up to 1024 points in the first 7200 seconds. The file limit is 1 MiB.

The desktop lane editor omits the `at` prefix. An edited slider clears its own lane. A manual live edit replaces all automated values for the current session. Stop and restart to replay the remaining lanes. Live tempo must equal one.

## CLAP

Copy the extracted `TimbreDial.clap` bundle to a CLAP folder recognized by the host. On macOS the per-user location is `~/Library/Audio/Plug-Ins/CLAP`. On Linux a common per-user location is `~/.clap`. Rescan and insert the stereo audio effect. The plugin has no device or mic permission path. Use host automation for the fourteen continuous parameters and bypass. The plugin supports float32, with the spectral processor and a host-reported latency of 512 to 16384 frames depending on rate. The plugin accepts 1 to 768 kHz, including fractional host rates. The CLI and app retain their file and live rate limits. The host test checks the binary interface separately from third-party DAWs.
