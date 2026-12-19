# TommyRompler: credits

- Engine: ours, MIT (`engine/LICENSE`). Ideas from [sfizz](https://github.com/sfztools/sfizz) (BSD-2-Clause) and from the closed program's
  sampler (the user's own).
- Framework: [JUCE](https://juce.com) (AGPLv3, or a commercial licence).
- **The General MIDI set inside the plug-in** (`Contents/Resources/library`), fetched from its makers' repositories while building and
  shipped as their files are, apart from WAV and AIFF made FLAC (lossless):
  - the [Discord SFZ General MIDI Bank](https://github.com/sfzinstruments/Discord-SFZ-GM-Bank) (built from commit `7a9c478`), by its
    contributors (Jeff Learman, Sam Gossner / Versilian Studios, DSmolken / Karoryfer, David Viens / Plogue and others): each instrument
    under CC0 or CC BY, its creator and licence in its .sfz file and readme, which ship with it;
  - [VSCO 2 Community Edition](https://github.com/sgossner/VSCO-2-CE) 1.1.0 by Versilian Studios (CC0): the instruments `library/gm-vsco.tsv`
    names, with its LICENSE and readme;
  - the Fluid (R3) SoundFont, `FluidR3_GM.sf2`, Copyright (c) 2000-2002, 2008 Frank Wen, MIT licence (from Debian's
    `fluid-soundfont-gm` 3.1-6): every GM instrument and kit the two above have not; its licence (`COPYING.txt`) and readme ship with it.
- SoundFont reading: written from the SoundFont 2.04 specification (E-mu/Creative), no other player's code.
- Sounds used in tests: [VSCO 2 Community Edition](https://github.com/sgossner/VSCO-2-CE) by Versilian Studios (CC0);
  [Upright Piano KW](http://freepats.zenvoid.org/Piano/acoustic-grand-piano.html#UprightKW), FreePats (CC0).
