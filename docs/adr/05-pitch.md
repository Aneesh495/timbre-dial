# Keep spectral lobes together

Moving every bin by the pitch ratio spreads a partial across unrelated phase trajectories.

## Decision

Unwrap the phase residual against the analysis advance. Advance each peak at its requested frequency and preserve the source phase offsets within its region. Rebuild negative frequencies by conjugation.

## Consequences and checks

The fixed-window algorithm blurs short events. Compare Lift and Grains at the same interval and inspect the adjacent harmonics in their spectrograms.

[Implementation](../../src/engine.cpp) · [Editable diagram](../diagrams/05-pitch.dot)

![Phase locking](../diagrams/05-pitch.png)
