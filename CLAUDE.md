# TommyRompler: rules

- `engine/` is MIT and the user's own code: a closed program of the user's, to be sold, takes it in. Copy nothing into it from GPL or LGPL code (our shell is
  GPL-3 by ToneWerk; FluidSynth is LGPL). Ideas from sfizz (BSD-2) are fine; code copied from it keeps its notice.
- The engine uses JUCE only in `JuceReader.cpp`. Nothing of the plug-in, the shell or a GUI goes into `engine/`.
- Support for the arranger keyboard is open code here (the user, 2026-12-18: others who want to sample their own keyboard are free to): the
  drum-setup SysEx (each key's level, pitch and pan), the kit handling, the XG address map. Tables the user or we made (the user's own `.ins` voice list, maps
  and .json generated from it) may be committed and shared (the user, 2026-12-18: no manufacturer PDFs, but .ins files the user made are
  fine). What never goes into the repository, a release or to anybody: the manufacturer's PDFs (a user fetches them), other people's files,
  and the keyboard's sounds (sampled kits and voices). The README does not name the keyboard (the user, 2026-12-19); other files may.
- The plug-in ships a GM set (`tools/make_gm_pack.py`, made while building from FluidR3_GM, the Discord GM bank and VSCO 2 CE): free
  samples (CC0, CC BY, MIT) only, never anything sampled from the keyboard. A test reads every instrument of it, and none may play a
  built-in sound: the Discord bank's unfinished instruments are a sine, which shipped once and was heard as "blipp/sinus lyder" for a
  guitar (the user, 2026-12-19). "Complete" means every program and kit plays a sample; check that, not that files read.
- `Contents/Resources/TommyRompler-kit-keys.tsv` (= `docs/kit-keys.tsv`) is read by the JJazzLab fork at run time to split a drum
  part (kit pieces with grade same/near to a GM-mapped drum plug-in, the rest here): its column names and order stay; new columns go at
  the end. The GM set has a stand-in kit at every kit address in it (`gm-kits.tsv`, made from the table).
- A melodic address no library names plays what the same program plays in bank 0 (`Library::entryFor`): styles made for GS and
  General MIDI 2 instruments number their sounds in banks no map has (GS the variation in the MSB, GM2 its melodic bank 121 with the
  variation in the LSB), and every such part was silent (the user, 2026-12-25). Bank 120, GM2's rhythm bank, is drums on any channel
  and gets a kit by the kits' own stand-in chain. An exact entry always wins, and so does a map's own line (a Mega Voice's stand-in
  with its `keys`); a program bank 0 has nothing for stays silent. Banks 8 and 64 are never stood in for this way: there the program
  is not General MIDI's (8/5/18 is a pick bass, 0/0/18 a rock organ; 64 is XG's effects), and the first version of the rule would have
  played a sitar for a blues harp at 8/81/104 (found by the JJazzLab fork's session the same evening, before any install).
- An opcode the parser does not know is listed (`Instrument::unknown`), never silently dropped.
- Audio thread: `Player::render` and the MIDI calls allocate nothing. `load` and `prepare` happen with the audio stopped.
- CC120, CC121 and CC123 act at once; nothing is kept from one song to the next (a host seeking sends them, then the whole state).
- A release is never shorter than 5 ms.
- A GM or XG System On goes first among the messages at its moment: a song's tracks may put it after the bank and program at the same
  tick (JJazzLab, 2026-12-18).
- A note waits for its instrument: until the one wanted is read, nothing plays it, never the instrument from before (the user heard "a
  piano sound" for a kit's first bars, 2026-12-18).
- A fresh channel, and one after a GM or XG System On, reads nothing until a sound is asked for: a program change, a project's
  state, or its first note (live that note waits for it; offline it is read first). JamKomp's instances each read a piano nobody
  played, 3.7 s at 48 kHz (the user, 2026-12-20: "Ikke laste piano uten at det spørres om").
- A drum part's setup starts afresh at a program change to another kit (the keyboard does it at every program change); the same
  program again keeps it: JamKomp and hosts send bank and program again before Play, and the setup only at tick 0 (2026-12-20).
- Chance comes from `std::minstd_rand` through the engine's own `unit()`, never a `std::*_distribution`: those differ between MSVC
  and libc++, and the same song must pick the same samples everywhere (an Android build of the engine rendered a song bit for bit
  as Windows does only after this, 2026-12-21).
- Samples are kept as 16 bit (`Sample::store`): a 16-bit file exactly, anything else (Ogg, resampled, 24 bit) scaled to its own peak.
  Half the memory of float: a song of 14 voices was 1335 MB as float, too much for a tablet's 2.7 GB free (2026-12-21); its render
  differs from float's by at most 1 LSB of a 16-bit output.
- Tests open no sound card: `common/build.ps1 sampler/TommyRompler -Test`.
