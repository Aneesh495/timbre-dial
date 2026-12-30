# Bound the two UI queues

An audio callback must keep moving when the main thread is busy. A lock or a message allocation can delay an entire buffer.

## Decision

Use two fixed-size single-producer single-consumer rings. Release publication follows the slot write. Acquire precedes the read. The UI retries a full control queue and consumes the latest available meter.

## Consequences and checks

A stalled UI may miss intermediate meters. Frame counts live in the callback. A full queue never expands. Test saturation and a resumed consumer.

[Implementation](../../src/live.hpp) · [Editable diagram](../diagrams/03-queue.dot)

![Thread ownership](../diagrams/03-queue.png)
