# TommyRompler: rules

- `engine/` is MIT and the user's own code: a closed program of the user's, to be sold, takes it in. Copy nothing into it from GPL or LGPL code (our shell is
  GPL-3 by ToneWerk; FluidSynth is LGPL). Ideas from sfizz (BSD-2) are fine; code copied from it keeps its notice.
- The engine uses JUCE only in `JuceReader.cpp`. Nothing of the plug-in, the shell or a GUI goes into `engine/`.
- Genos support is open code here (the user, 2026-12-18: "Om andre folk vil sample sin Genos, så står de fritt til å gjøre det"): the
  drum-setup SysEx as key gains, the kit handling, the Yamaha address map. Tables the user or we made (the user's `genos103.ins`, maps and
  .json generated from it) may be committed and shared (the user, 2026-12-18: "Ja, vi bør unngå å dele PDF. Yamaha er skumle folk. Men .ins
  filer jeg har laget selv er ok"). What never goes into the repository, a release or to anybody: Yamaha's PDFs (a user fetches them),
  other people's files, and Genos sounds (sampled kits and voices).
- An opcode the parser does not know is listed (`Instrument::unknown`), never silently dropped.
- Audio thread: `Player::render` and the MIDI calls allocate nothing. `load` and `prepare` happen with the audio stopped.
- CC120, CC121 and CC123 act at once; nothing is kept from one song to the next (a host seeking sends them, then the whole state).
- A release is never shorter than 5 ms.
- A GM or XG System On goes first among the messages at its moment: a song's tracks may put it after the bank and program at the same
  tick (JJazzLab, 2026-12-18).
- A note waits for its instrument: until the one wanted is read, nothing plays it, never the instrument from before (the user heard "a
  piano sound" for a kit's first bars, 2026-12-18).
- Tests open no sound card: `common/build.ps1 sampler/TommyRompler -Test`.
