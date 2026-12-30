# Acceptance status

- G01 covers 200 known synthetic phrases and 200 licensed recordings. Speech estimates use input-relative targets. No labeled human formant ground truth is available.
- G02 covers a 60-second physical stream, nine measured virtual round trips and three private CoreAudio removal and rearm trials. The acoustic test accepted three of five quiet trials with a median round trip of 131.91 ms at 256 frames, and one 128-frame trial at 137.31 ms. One 512-frame trial returned 159.35 ms. Four follow-up attempts timed out. Physical cable unplug remains open. [Device results](device.md)
- G03 covers control changes, bypass alignment, output ceilings and exact long-file length. The transition check bounds adjacent steps on a particular fixture. General click audibility and timing at internal word boundaries remain open.
- G04 has a blinded comparison protocol and stimuli. Naturalness and intelligibility require listeners. Synthetic noise, quantization and consonants are included in the tests.
- G05 covers explicit arming, real stream stop, private endpoint loss and simulated dropout, synthetic recording and sample-level readback, failed file publication and altered evidence. The real operating-system permission and recording workflow remains unverified.
- G06 covers an AppKit application, an offline CLI and a CLAP effect tested with the repository host. The release must also pass checks on the tagged assets. The external CLAP validator passed 33 tests and skipped 11. The upstream reference host verified pitch, bypass and stereo isolation. A third-party DAW session remains open.

The release is a preview. The full flagship implementation and history requirements remain open. The [evidence guide](evidence.md) describes each measurement and its limits.
