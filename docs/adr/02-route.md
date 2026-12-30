# Require explicit input and output

An implicit fallback could route a microphone to a speaker or an unintended virtual endpoint.

## Decision

Enumerate PortAudio devices, check exact channel counts and query the pair before opening. Observe CoreAudio defaults, liveness and the sample heartbeat. Stop on a device fault and require fresh arming.

## Consequences and checks

Run devices and formats without opening a stream. Test the unavailable route path with a nonexistent ID. Real unplug and reattachment require a physical session.

[Implementation](../../src/live.cpp) · [Editable diagram](../diagrams/02-route.dot)

![Device negotiation](../diagrams/02-route.png)
