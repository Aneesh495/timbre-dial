# Separate resonance from pitch

A carrier shift alone raises the apparent resonances. Direct envelope division can amplify tiny spectral components.

## Decision

Smooth the magnitude envelope twice, interpolate at the inverse formant scale and apply the ratio at a shared peak. Bound the gain correction to 0.08 through 8.

## Consequences and checks

A sparse harmonic grid limits accuracy. Measure both peaks before and after a formant-only edit with pitch held fixed. A shifted harmonic can still dominate the estimate.

[Implementation](../../src/engine.cpp) · [Editable diagram](../diagrams/06-shape.dot)

![Formant control](../diagrams/06-shape.png)
