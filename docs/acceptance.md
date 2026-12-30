# Acceptance status

- G01 covers 200 known synthetic phrases and 200 licensed recordings. Speech estimates use input-relative targets. No labeled human formant ground truth is available.
- G02 remains open for sustained physical capture, real unplug recovery, end-to-end dropout counts and measured hardware latency. The app and CLI use PortAudio. Enumeration, format negotiation and callback simulation have separate evidence.
- G03 covers control changes, bypass alignment, output ceilings and exact long-file length. The transition check bounds adjacent steps on a particular fixture. General click audibility and timing at internal word boundaries remain open.
- G04 has a blinded comparison protocol and stimuli. Naturalness and intelligibility require listeners. Synthetic noise, quantization and consonants are included in the tests.
- G05 covers explicit arming, simulated stop and dropout, failed file publication and altered evidence. The real operating-system permission and recording workflow remains unverified.
- G06 covers an AppKit application, an offline CLI and a CLAP effect tested with the repository host. The release must also pass checks on the tagged assets. Third-party DAW compatibility and a working virtual cable remain open.

The release is a preview. The full flagship implementation and history requirements remain open. The [evidence guide](evidence.md) describes each measurement and its limits.
