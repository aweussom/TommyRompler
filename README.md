# TommyRompler

Plays sample sets by bank and program, as a VST3 for Windows 11: one MIDI channel of a GM/XG synth, one copy per track. Made to play the
Genos styles JJazzLab sends, in place of FluidSynth. It records nothing; the Genos sampling robot is a project of its own.

- Bank select (CC0, CC32) and program choose the instrument; drums on channels 9 and 10, and for bank 126 or 127 (the parameter Mode
  can force melodic or drums).
- GM and XG System On start afresh; CC7, 10, 11, 64, 120, 121, 123 and the pitch bend; the XG drum-setup level SysEx
  (`F0 43 1n 4C 3s kk 02 vv F7`; setup 0 is channel 10's, 1 channel 9's) sets each key's level, (vv/127)².
- Instruments are SFZ files or SoundFonts (SF2), found through libraries (`source/Libraries.h`, `engine/Library.h`): maps of
  bank/program to file, and kit folders named `MMM-LLL-PPP-Name`. On this machine `%APPDATA%\TommyRompler\libraries.txt` names them.
  A map line may name `x.sf2` (the preset of the same bank and program in it, else bank 0, or 128 for drums) or `x.sf2@bank/program`.
  Maps in a folder are read in name order; of two equal lines the later wins.
- The library in the bundle (`library/`): `gm-discord.tsv`, the [Discord SFZ GM Bank](https://github.com/sfzinstruments/Discord-SFZ-GM-Bank)
  (CC0 and CC BY) for every GM program and kit, also under Genos' banks 104 (GM's numbers) and 8 (Mega Voices, by their kind:
  `tools/make_gm_map.py` from the user's `genos103.ins`); then `gm-vsco.tsv`, VSCO 2 CE where it has the instrument. A stop-gap for the
  JJazzLab fork until the voices are sampled: Yamaha's kits come from sampled kits, which a GM kit never stands in for. Both banks
  live at `../../ext` (`git clone https://github.com/sfzinstruments/Discord-SFZ-GM-Bank` there).
- An instrument is read on a thread of its own when the program changes; offline, before the next sound, so nothing is lost.

`engine/` is a library of its own under the MIT licence (`engine/LICENSE`), for other programs to take in. It uses JUCE only to read
sound files (`engine/JuceReader.cpp`). The plug-in around it is GPL-3.0-or-later.

## On the command line

`build\rompler_artefacts\Release\rompler.exe`, offline, no sound card:

    rompler render <x.sfz> <in.mid> <out.wav>                   every channel through one instrument
    rompler play <in.mid> <out.wav> [--library p] [--stems folder] [--drums n] [--melodic n] [--rate hz] [--tail s]

`play` tells which instrument each channel took and what it could not find.

## Building

From `instruments/`: `pwsh -File common\build.ps1 sampler\TommyRompler -Test`. The test `[vsco]` reads all 75 instruments of VSCO 2 CE if it
is at `../../ext/vsco2ce` (`D:/devel/aweussom/cplusplus/ext/vsco2ce`).

## Code signing policy

Free code signing provided by [SignPath.io](https://about.signpath.io/), certificate by [SignPath Foundation](https://signpath.org/).
Releases are built on GitHub from this repository (`.github/workflows/release.yml`) and signed only from those builds.

- Committers and reviewers: [aweussom](https://github.com/aweussom)
- Approvers: [aweussom](https://github.com/aweussom)

**Privacy policy:** this program will not transfer any information to other networked systems unless specifically requested by the
user or the person installing or operating it.
