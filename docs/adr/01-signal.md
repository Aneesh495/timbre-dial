# Use one engine per channel

Live monitoring, rendering and plugin automation need identical pitch and envelope math. The ports differ in who owns the clock.

## Decision

Construct one Engine per input channel. The host or monitor drives process at unit speed. Offline rendering can also drive frame and emit. Keep UI, file and device operations outside the engine.

## Consequences and checks

Compare the app exercise and CLI render byte for byte. The plugin host test feeds silence to the right channel and checks isolation. Stereo analysis costs roughly twice the work.

[Implementation](../../src/engine.cpp) · [Editable diagram](../diagrams/01-signal.dot)

![Shared engine](../diagrams/01-signal.png)
