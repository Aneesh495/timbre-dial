# Derive time from integer output frames

Accumulating rounded advances loses samples over a long file. A live source also cannot supply future samples indefinitely.

## Decision

Use a windowed sinc converter for file rate changes. For offline tempo, derive each source center from its output index and use a fixed synthesis hop. Restrict live tempo to unity.

## Consequences and checks

The frame count stays deterministic. A slow or fast render can still smear consonants. The 180-second fixture checks the length at a nonintegral factor.

[Implementation](../../src/render.cpp) · [Editable diagram](../diagrams/08-clock.dot)

![Time and rate](../diagrams/08-clock.png)
