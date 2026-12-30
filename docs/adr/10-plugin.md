# Expose CLAP as a stereo effect

A plugin needs host-managed buffers, exact latency reporting and automation. Device code in a DAW would create duplicate input ownership.

## Decision

Use CLAP 1.2.11. Allocate both engines at activation. Publish the window size to the host and handle global value events at their frame offsets. Validate all state values before applying them.

## Consequences and checks

The test host checks loading, pitch, delay, bypass, partial state reads and rejected revisions. DAW integration requires separate host trials.

[Implementation](../../plugin/clap.cpp) · [Editable diagram](../diagrams/10-plugin.dot)

![Plugin lifecycle](../diagrams/10-plugin.png)
