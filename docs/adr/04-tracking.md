# Measure periodicity separately from synthesis

A weakly periodic fricative can produce a misleading fundamental. Transposing it like a stable vowel smears consonants.

## Decision

Use a fixed comparison interval and the cumulative mean normalized difference. Accept the first local minimum below 0.22 and interpolate its lag. Keep more direct high-frequency energy when the tracker rejects voicing.

## Consequences and checks

The lag bound makes low fundamentals harder to follow at high rates. Compare against independent autocorrelation on held vowel windows and count missing pairs.

[Implementation](../../src/engine.cpp) · [Editable diagram](../diagrams/04-tracking.dot)

![Pitch and voicing](../diagrams/04-tracking.png)
