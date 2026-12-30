# Four paths through the code

## From a vowel to the output ring

[Engine](../src/engine.cpp) reads the delayed dry sample at the write position before replacing it. At each hop it copies the ring in time order. The tracker and transform share the same window. Phase increments account for the difference between an expected FFT-bin rotation and the measured rotation. The nearest spectral peak supplies the new phase for neighboring bins.

For a pitch shift of four semitones the carrier ratio is about 1.26. A formant shift of zero keeps the envelope lookup on the original frequency axis. The envelope correction is limited, so narrow peaks can still move. The sine analysis and synthesis windows overlap four times. Dividing by two normalizes their squared sum.

## From an armed window to the first frame

[AppKit](../app/Dial.mm) starts with input off. The Start action requests microphone access only after the user arms a route. [Stream](../src/live.cpp) checks both endpoints, negotiates a common rate and opens one duplex stream. It owns the monitor until the PortAudio handle closes.

The [two queues](../src/live.hpp) isolate meter reads and edits from the callback. A control change replaces the current settings at a block boundary. Previous synthesis frames drain through the overlap ring. The user can record the processed output for up to 60 seconds. Stop ramps the last samples down and publishes the buffer after closing the stream.

## From a profile to a file

[Profile](../src/profile.cpp) validates a complete candidate and rejects duplicate keys or unordered automation points. [Render](../src/render.cpp) uses the same channel processor as the monitor when tempo is one. It flushes one window and drops the startup delay. A tempo change uses interpolated source windows and a fixed output clock.

[Wave](../src/wave.cpp) checks the RIFF length, format, sample count and sample range. Publication closes a temporary sibling before linking it to the requested name. A collision leaves the original intact. The [CLI test](../tests/cli.py) also verifies restart from a saved profile.

## From a host event to a saved session

[CLAP](../plugin/clap.cpp) exposes a single stereo input and output. The host activates two engines at its sample rate. A global value event takes effect at the supplied frame offset. Latency is the window size. The host can reset without reallocating buffers.

State contains a version and fifteen float values. The loader reads short transfers until the state is complete and validates every parameter before applying changes. The [test host](../tests/plugin.cpp) loads the actual binary, sends a pitch event, checks the right channel stays silent and exercises delayed bypass and state restoration.
