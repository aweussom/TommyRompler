# TommyRompler

Our own sampler, as a VST3 for Windows 11. It plays SFZ instruments today; SF2 and the 16 channels of a GM/XG synth for the styles JJazzLab
plays come next (`TODO.md`).

`engine/` is a library of its own under the MIT licence (`engine/LICENSE`), for other programs to take in as it is. It uses JUCE only to read
sound files (`engine/JuceReader.cpp`). The plug-in around it is GPL-3.0-or-later.

## Building

From `instruments/`: `pwsh -File common\build.ps1 sampler\TommyRompler -Test`. The test `[vsco]` reads all 75 instruments of VSCO 2 CE if it is
at `../../ext/vsco2ce` (`D:/devel/aweussom/cplusplus/ext/vsco2ce`), and is skipped otherwise. `build\Tests.exe "[.file]"` plays a MIDI file
through an SFZ into a WAV (`SFZ`, `MIDI`, `OUT`, `TAIL`, `RATE`).
