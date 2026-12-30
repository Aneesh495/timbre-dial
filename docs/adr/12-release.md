# Bind every release to its source

A checksum can authenticate changed data if it is regenerated after a semantic alteration. A tag alone gives no proof of the distributed executable.

## Decision

Build from a clean tagged checkout, replay the captured files and check pinned inputs, sample counts, the declared preset sequence and origin. Stage release assets with hashes and verify downloads.

## Consequences and checks

Reject rewritten microphone flags, source revisions, audio lengths, altered amplitudes, preset substitutions and changed callback sizes. Preserve physical and listener gaps in release notes.

[Implementation](../../research/verify.py) · [Editable diagram](../diagrams/12-release.dot)

![Release evidence](../diagrams/12-release.png)
