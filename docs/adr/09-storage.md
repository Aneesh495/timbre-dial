# Publish only complete files

A malformed lane must leave the previous controls intact. A failed export must preserve a file already at the destination.

## Decision

Parse the complete candidate before replacing state. Write a sibling temporary file and publish with an exclusive hard link. Remove the temporary name on success or failure.

## Consequences and checks

A filesystem without hard links fails cleanly. The CLI checks invalid versions, repeated keys, bad lanes, truncated audio and collisions.

[Implementation](../../src/wave.cpp) · [Editable diagram](../diagrams/09-storage.dot)

![Profile and file publication](../diagrams/09-storage.png)
