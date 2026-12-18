# TommySampler: rules

- `engine/` is MIT and the user's own code: a closed program of the user's, to be sold, takes it in. Copy nothing into it from GPL or LGPL code (our shell is
  GPL-3 by ToneWerk; FluidSynth is LGPL). Ideas from sfizz (BSD-2) are fine; code copied from it keeps its notice.
- The engine uses JUCE only in `JuceReader.cpp`. Nothing of the plug-in, the shell or a GUI goes into `engine/`.
- The open core holds nothing Genos-specific and no a closed program of the user's name. Genos things (the drum-setup SysEx as key gains, Genos kits) belong to an
  internal layer on top, for a closed program of the user's and the user's testing (agreed with the closed program's session, 2026-12-18).
- An opcode the parser does not know is listed (`Instrument::unknown`), never silently dropped.
- Audio thread: `Player::render` and the MIDI calls allocate nothing. `load` and `prepare` happen with the audio stopped.
- CC120, CC121 and CC123 act at once; nothing is kept from one song to the next (a host seeking sends them, then the whole state).
- A release is never shorter than 5 ms.
- Tests open no sound card: `common/build.ps1 sampler/TommySampler -Test`.
