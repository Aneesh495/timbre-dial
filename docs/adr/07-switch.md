# Align bypass with the processed stream

A bypass that jumps to the current input loses a full window of time. Discontinuous effect changes produce impulses.

## Decision

Delay dry input by one window. Successive synthesis frames overlap through the same ring. Ramp the wet coefficient, smooth gain and cap output.

## Consequences and checks

The ceiling takes precedence over identity for hot signals. Compare bypass samples in the simulated session and inspect maximum steps around the three switches.

[Implementation](../../src/engine.cpp) · [Editable diagram](../diagrams/07-switch.dot)

![Preset switching](../diagrams/07-switch.png)
