# TommyRompler

**[Download TommyRompler for Windows (TommyRompler-Setup.exe)](https://github.com/aweussom/TommyRompler/releases/latest/download/TommyRompler-Setup.exe)**,
or [all the Tommy instruments at once](https://github.com/aweussom/TommyCommon/releases/latest/download/TommyInstruments-Setup.exe) (a small installer that lets you tick the ones you want and fetches them).
Windows 10 or 11, 64-bit; it installs the VST3 plug-in where every host looks for it, with a complete General MIDI set inside (about
600 MB of free samples), so it plays out of the box. Windows may say the installer is from an unknown publisher (it is not code-signed):
click *More info*, then *Run anyway*. Uninstall it under *Settings > Apps*.

Plays sample sets by bank and program, as a VST3 for Windows 11: one MIDI channel of a GM/XG synth, one copy per track. Made to play the
arranger styles JJazzLab sends, in place of FluidSynth. It records nothing; the sampling robot is a project of its own.

- Bank select (CC0, CC32) and program choose the instrument; drums on channels 9 and 10, and for bank 120 (General MIDI 2's rhythm
  bank), 126 or 127 (the parameter Mode can force melodic or drums).
- A bank no library names plays what the same program plays in bank 0, as a GS or XG module does for a variation it lacks: a song or
  style numbered for a GS or General MIDI 2 instrument gets each part's GM sound rather than silence. Not in banks 8 and 64, where the
  program is not General MIDI's: there an address without an entry stays silent.
- GM and XG System On start afresh; CC7, 10, 11, 64, 120, 121, 123 and the pitch bend; the XG drum-setup SysEx
  (`F0 43 1n 4C 3s kk pp vv F7`; setup 0 is channel 10's, 1 channel 9's, or as the XG part mode says) sets each key's level (pp 02,
  (vv/127)²), pitch (00 semitones, 01 cents, 40 none) and pan (04: 01 left, 40 centre, 7F right, 00 random per note). The pan replaces the
  instrument's own; a stereo sample is moved by balance from where its two sides put it. Sends, filter and envelope are not read yet. A program change to another kit starts its setup afresh, as
  on the keyboard; the same program again keeps it.
- Instruments are SFZ files or SoundFonts (SF2), found through libraries (`source/Libraries.h`, `engine/Library.h`): maps of
  bank/program to file, and kit folders named `MMM-LLL-PPP-Name`. On this machine `%APPDATA%\TommyRompler\libraries.txt` names them.
  A map line may name `x.sf2` (the preset of the same bank and program in it, else bank 0, or 128 for drums) or `x.sf2@bank/program`.
  Maps in a folder are read in name order; of two equal lines the later wins.
- The library in the bundle (`Contents/Resources/library`, made from the maps in `library/` by `tools/make_gm_pack.py` while building):
  `gm-0-fluid.tsv`, [FluidR3_GM](https://packages.debian.org/fluid-soundfont-gm) (Frank Wen, MIT) for every GM program and kit,
  also under the arranger keyboard's banks 104 (GM's numbers) and 8 (Mega Voices, by their kind: `tools/make_gm_map.py` from the user's
  own `.ins` voice list); then `gm-discord.tsv`, the [Discord SFZ GM Bank](https://github.com/sfzinstruments/Discord-SFZ-GM-Bank) (CC0
  and CC BY) for the ten programs and the kit it has finished (its others are placeholders that play a sine, left out); then
  `gm-vsco.tsv`, VSCO 2 CE where it has the instrument. A Mega Voice's stand-in plays keys 0-95 only (`keys 0-95` after the file):
  a Mega Voice keeps its noises (strums, slides) above, which a GM instrument would play as high notes. A stop-gap for the
  JJazzLab fork until the voices are sampled. A kit at the keyboard's own addresses (bank 127) plays a sampled kit when one is installed,
  else a GM kit; percussion kits (bank 126) only exactly. Only the instruments the maps name go in, as FLAC (lossless), but a sample
  with a loop in it stays WAV or AIFF. To build, both banks live at `../../../ext` beside the instruments' folder
  (`git clone https://github.com/sfzinstruments/Discord-SFZ-GM-Bank`, VSCO 2 CE 1.1.0 at `ext/vsco2ce/VSCO-2-CE-1.1.0`, and
  `ext/fluidr3/FluidR3_GM.sf2`, which `make_gm_pack.py` fetches from Debian's package, checked, when it is not there); the release
  workflow fetches them itself. Nothing of them is kept in this repository.
- An instrument is read on a thread of its own when the program changes; offline, before the next sound, so nothing is lost.

`engine/` is a library of its own under the MIT licence (`engine/LICENSE`), for other programs to take in. It uses JUCE only to read
sound files (`engine/JuceReader.cpp`). The plug-in around it is GPL-3.0-or-later.

## Sixteen parts

**Parts** chooses how many MIDI channels one copy plays:

- **1** (the default): one channel, one copy per track, as a host such as JJazzLab uses it.
- **16**: all sixteen channels in one copy, as a sound module or a multi-timbral sampler. The panel is a rack, one row per channel:
  what it plays, its bank and program, level, pan, mute, solo, where it goes, and a meter.

Each part goes into the mix, or out on an output of its own: the plug-in has sixteen more stereo outputs, **Part 1** to **Part 16**,
off until the host turns them on. A part whose output is on leaves the mix.

**Choosing by name.** Click what a channel plays (or **Choose...** with one part): a browser opens with the categories along the
top, their types below them, and the instruments in a list. A click plays it at once (it sends the bank MSB, LSB and program, so a
project keeps it as before); **Search all** looks through every category. The names and categories come from *labels* in a library
map, one line each, tabs between the last three fields:

    label <msb> <lsb> <program>	<category>	<type>	<name>

A label at MSB 126 or 127 names a kit. What has no label is listed under its file's or kit folder's name, last. `tools/make_labels.py`
writes labels from a Cakewalk instrument definition (`.ins`) whose names carry their category in brackets, as
`MIDIGrand (Legacy Piano Live!)`; name the file it writes in `libraries.txt`.

**On its own.** `TommyRompler.exe` is the same synth as a program, with sixteen parts from the start. Choose the MIDI input port
(loopMIDI, for example) and the sound card in its Options; a small buffer keeps live playing tight. Programs that only send MIDI can
play it that way.

## On the command line

`build\rompler_artefacts\Release\rompler.exe`, offline, no sound card:

    rompler render <x.sfz> <in.mid> <out.wav>                   every channel through one instrument
    rompler play <in.mid> <out.wav> [--library p] [--stems folder] [--drums n] [--melodic n] [--rate hz] [--tail s]

`play` tells which instrument each channel took and what it could not find.

## A log, for finding a delay

Set the environment variable `TOMMYROMPLER_LOG` to a file (for example `C:\Temp\rompler.log`) before starting the host. Every
TommyRompler then appends to it, with the time to the millisecond:
- when it is made and given a project's state;
- the host's sample rate;
- each instrument it reads, with how long reading took;
- when the instrument is handed over and plays;
- the first note played;
- notes left out while their instrument was still being read.

Without the variable it writes nothing.

## Building

From `instruments/`: `pwsh -File common\build.ps1 sampler\TommyRompler -Test`. The test `[vsco]` reads all 75 instruments of VSCO 2 CE if it
is at `../../ext/vsco2ce` (`D:/devel/aweussom/cplusplus/ext/vsco2ce`).

## Privacy policy

This program will not transfer any information to other networked systems unless specifically requested by the
user or the person installing or operating it.
