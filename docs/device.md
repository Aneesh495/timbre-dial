# CoreAudio device study

The [device receipt](../research/results/device.json) records local hardware and virtual tests on a MacBook Air with macOS 26.7.2, PortAudio 19.7.0 and a 48 kHz sample rate. It identifies the local CLI build and the separate recovery harness by source revision and SHA-256. Input audio stayed in memory. The public receipt contains frame counts, callback times, host delays, switch requests and outcomes.

## Physical input and output

The built-in microphone and speakers ran in duplex with the speakers muted. A 60-second request at 256 frames processed 2,884,864 frames in 11,269 callbacks including the final stop ramp. The callback reported zero dropouts and zero deadline misses. Maximum work time was 529.25 µs against a 5,333 µs buffer interval.

Lift ran first. Whisper, Bypass and Choir were queued at frames 48,896, 98,560 and 147,968. The observed host timestamp difference was 21.5 ms. The DSP adds 1,024 frames, or 21.33 ms. The muted acoustic probe failed the correlation threshold. A separate test with the speakers unmuted measured the physical path below.

## Acoustic round trip

The [independent probe](../tests/acoustic.cpp) sent four 100 ms chirps through the built-in speakers at 48 kHz, separated by 500 ms. The recorder held the input in memory and passed it through a pipe to [the analyzer](../research/acoustic.py). No microphone waveform was saved. The calculation includes output buffering, the speaker, air, the microphone and input buffering. The probe bypassed the voice DSP.

The analyzer band-limited the microphone signal to 550–3500 Hz and cross-correlated it with the emitted chirp. It searched the first 150 ms of possible delay. The last 512-frame tests used a 300 ms search window. All four peak lags had to agree within three samples. Each peak also had to exceed five times the largest silent-control peak and ten times the median correlation magnitude. The silent controls were the intervals before and after the chirps.

Three of five trials in the quiet retry passed at 256 frames. The accepted round trips were 131.91, 125.81 and 132.48 ms. The **median was 131.91 ms**. The 6.67 ms spread is between stream starts. The 21.5 ms host timestamp difference did not predict the observed acoustic delay.

The [acoustic receipt](../research/results/acoustic.json) retains two failed unmuted CLI probes, five failed early repeated probes, all five quiet trials and twelve additional trials at 128 and 512 frames. The output level was 6% at the start of the first batch, 13% before the quiet retry and 19% after the final two trials. The exact level per trial was not monitored.

The 128-frame retry measured 137.31 ms in one of four attempts. One 512-frame trial returned 159.35 ms at 19% speaker volume. Its four returns agreed within one sample. Four earlier trials failed the correlation checks and four later trials timed out. The instrumented retry stalled in PortAudio's start call. A subsequent virtual probe still returned 16 ms at 256 frames. The 128- and 512-frame tests ran with different system audio levels from the 256-frame trials. A buffer-size trend cannot be inferred. The test now rejects a peak above 0.025 when the speaker setting exceeds 25%. These are measurements of one machine and one room. The verifier recomputes the acceptance rule from retained correlation statistics.

## Virtual loopback

The same Microsoft Teams Audio device supplied both ports. The short chirp went through the local driver with no meeting or network destination. The operator command measures the delay between the outgoing chirp and its return with the voice transform bypassed. Each block size ran three times.

| Block frames | Returned samples | Median round trip | Host timestamps |
|---:|---:|---:|---:|
| 128 | 640 | 13.33 ms | 24.00 ms |
| 256 | 768 | 16.00 ms | 26.67 ms |
| 512 | 1,024 | 21.33 ms | 32.00 ms |

All three repeats agreed within each group. The host timestamp difference and the observed loopback lag measure different paths. The three buffers produced 3,939 callbacks in total with zero reported misses or dropouts.

## Device loss

The [recovery harness](../tests/hotplug.mm) creates a process-private aggregate over the virtual driver. It waits for 12,000 frames, destroys only that endpoint, checks that the stream reports a device change and refreshes the device list. A replacement must run after an explicit rearm. All three trials passed. This covers CoreAudio endpoint loss. A physical cable disconnect remains open.

## Repeat

First check the IDs with `build/timbre devices`. Substitute the actual local IDs before arming. Use an isolated route with no other clients. The probe emits a short chirp. A muted speaker cannot supply an acoustic return.

```sh
python3 research/device.py research/results/device.json
python3 research/acoustic.py --verify research/results/acoustic.json
python3 research/acoustic.py --arm yes --block 256 --peak 0.24
build/timbre devices
build/timbre monitor 1 2 --arm yes --rate 48000 --block 256 --switch-demo yes --seconds 60
build/timbre loopback 3 3 --arm yes --rate 48000 --block 256 --outputs 1
build/hotplug --arm yes
```

The verifier checks the sampled clock, callback totals, switches, probe lags and fault outcomes. The original per-sample microphone waveform is unavailable for independent correlation.

## External plugin test

The [validator report](../research/results/clap.json) records 33 passes, 11 skips and zero failures from [CLAP Validator 0.4.1](https://github.com/free-audio/clap-validator/releases/tag/0.4.1). The first run exposed unsupported high sample rates and bypass display conversions. The revised plugin accepts fractional rates and maps stepped bypass text to a valid state. The skips cover optional extensions or cases outside the plugin's interface. A DAW session remains a separate test.

The [reference host comparison](https://github.com/Aneesh495/timbre-dial/actions/runs/52808286584) used the actual [free-audio CLAP host](https://github.com/free-audio/clap-host/tree/c8ce3ee3800fc605d31ffb077991004f26e8cb03) with a [test driver](../tests/reference_host.cpp) in place of its audio device. The host sent a four-semitone pitch change and then bypass. The published rc.2 plugin ignored both port-zero events. Its output stayed near 220.8 Hz and the bypass error was 0.000690341. The corrected build measured 278.4 Hz, exact delayed bypass and a silent right channel across 51,200 frames. Both builds used the same 220 Hz input and the same upstream parameter queue.

```sh
clap-validator validate --jobs 2 --json --hide-output build/TimbreDial.clap
```

## Installed rc.3 retest

The [installation receipt](../research/results/rc3-install.json) binds the downloaded macOS zip, test harness and synthetic input to their hashes. The installed app's offline render matched the CLI. The bundled plugin passed the host test, and the independent validator again reported 33 passes and 11 skips. The private endpoint test recovered after removal. The virtual round trip was 16 ms with 375 callbacks at 256 frames.

The hosted rc.3 simulation recorded six deadline misses in 5,813 callbacks. Three occurred at 64 frames and three at 128. I repeated the same five buffer sizes three times on the Mac, reversing the order of the second pass. There was one miss across 17,439 callbacks. It occurred at frame 174,976 on a 128-frame block, with 2,934.71 µs of work against 2,666.67 µs available. The output hashes matched for every repeat at the same block size.

These are synthetic callback workloads. The separate 60-second hardware run reported zero misses at 256 frames. Neither run establishes a worst-case deadline guarantee.
