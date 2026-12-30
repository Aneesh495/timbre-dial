# Keep the analysis independent

The product tracker could repeat its own mistakes when scoring output. Real recordings have no labeled resonances.

## Decision

Use SciPy autocorrelation and smoothed power peaks. Compare to the synthetic parameters and separately to estimates from the input speech. Retain paired audio, FLAC sources and row-level summaries.

## Consequences and checks

Matched-frame selection can hide unvoiced failures. Report coverage and use a separate listening protocol for intelligibility.

[Implementation](../../research/measure.py) · [Editable diagram](../diagrams/11-measurement.dot)

![Measurement path](../diagrams/11-measurement.png)
