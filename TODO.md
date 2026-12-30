# Open

- Stand-ins for GS and General MIDI 2 numbering (2026-12-25, the rule in `Library::entryFor`), what is left:
  - A GS variation numbered 8 or 64 stays silent, because those two banks are kept out of the rule. Counted over 1,208 GS-numbered
    styles: 442 parts at MSB 8 (in 357 styles, 30 %) and 190 at MSB 64 (in 158), of 6,687 parts without a sample of their own. The
    address alone cannot tell them from the arranger keyboard's bank 8, and an exact entry there would be that keyboard's voice,
    possibly of another kind. So the one who knows the maker must say so: a host asks for 0/0/program itself for such a part
    (preferred, nothing to build here), or the song carries a GS reset and the sampler takes every bank as a variation after it.
  - A General MIDI 2 kit (bank 120) gets a kit by the stand-in chain, not one of its kind: both kits of a test style became the
    same one. A map with `drums 120 * N` lines can name the kit per program; the kit names are the maker's, so such a map is a
    user's own file, not this repository's. The second drum track of such a style is a percussion kit (the most used kit numbers
    in 690 styles are percussion kits), and a drum kit under it plays the wrong instruments on its keys: that needs the keys
    translated, as `docs/kit-keys.tsv` does for the keyboard's kits, not only a kit named.
  - Levels: the GM set's instruments are not matched to the sampled voices. One GS-numbered song peaked at +9.1 dBFS in the
    float file with every part playing, against -1.9 with drums and bass alone (not listened to).

- GM program 2 (Electric Grand) in the GM set: Greg Sullivan's CP80 (SFZ, CC BY 3.0, about 15 MB of the 40 MB E-Pianos set, the one
  TommyPiano's "CP80" uses) instead of the Discord bank's. Less urgent since TommyPiano stays in the laptop package (the user,
  2026-12-20); the address stays, only the sound improves. make_gm_pack.py must fetch it in CI like the others; CREDITS.md.

- "TommyRompler LE" for the user's laptop (the user, 2026-12-20): the same plug-in, its sampled voices and kits made smaller, private
  like them. Waits for soundfreeze's keyboard pianos, electric pianos and organs; then the laptop package drops TommyPiano (2.0 GB) and
  TommyDrums (740 MB: its kits are in the samples too). Measured on 150 random samples (FLAC 16-bit stereo today = 100 %): mono FLAC
  55 %, Vorbis q4 stereo 33 %, q6 stereo 48 %, q4 mono 22 %. Stereo, side vs mid: voices median -46 dB, but 42 % really stereo
  (strings, guitars, brass); kits median -8 dB, 78 % really stereo (panned pieces, room), so mono only where side is below about -40 dB.
  Vorbis, not Opus (48 kHz only and a pre-skip: bad for samples and loops); JUCE's registerBasicFormats reads Ogg Vorbis, untested
  here. Transients (cymbals, hi-hats) suffer most in lossy codecs (pre-echo): give kits a higher quality and listen to them first.
  The ZIP stays stored: FLAC and Vorbis do not shrink further.
  **Update 2026-12-20:** `tools/make_le.py` made it: 25,050 samples, 2,120 MB -> 651 MB (31 %), 9,296 mono, every length checked.
  The user heard no difference on a Sennheiser headset (A/B, same MIDI through the engine: bass, strings, steel guitar, sax, brass,
  JazzKit, RockKit). Next: the laptop package takes the LE copy.

- Loop seams in the sampled sustained voices (2026-12-20, 8/5/49 KinoLargeAmbiOctCb in 70sDisco1): loops of about 2 s, and on keys
  D3-E5 a step at the seam of 6-23 times the mean sample step and up to 3-5 dB more level at the loop's end than at its start: a faint
  pulse every 2 s on a held pad (the "very wrong" sound there was JJazzLab's stacked chords, fixed on their side). Two ways: the engine
  plays SFZ's loop_crossfade (not read today), or the sampling tool finds better loop points. First scan every looped set for seams
  (heavy: not while the keyboard is being recorded), then ask soundfreeze.
- The rest of the XG drum setup per key (pitch, level and pan are read, 2026-12-20): the alternate group (03), reverb, chorus and
  variation sends (05-07), filter cutoff and resonance (0B, 0C), EG attack and decay (0D-0F). The sends need the reverb and chorus
  in the host (TommyFX on JJazzLab's sends); filter and envelope are per voice here already.
- FluidR3_GM's kits: the stand-ins for the keyboard's brush kits could use its Brush kit (bank 128, program 40) rather than the
  Discord standard kit's snare 10 dB down; gm_kits() builds SFZ from SFZ regions only today.
- Drum kits by key (2026-12-19): `docs/kit-keys.tsv` (`tools/kit_keys.py`, from 4,738 factory styles of the current model and its
  predecessors and siblings, 5.6 M drum notes): per kit and key the notes, the styles, the GM key that stands in and how well. Of all
  notes: 77.7 % the same instrument in GM's keys 27-87, 8.4 % a near stand-in, 2.6 % none (loop elements, darbuka, cajon, djembe, SFX),
  11.4 % not known (SFX kits at 126/8, not sampled, no names). The part column: kit pieces (kick, snare, toms, hi-hat, cymbals) any
  GM-mapped drum instrument can play; perc for the rest. Done: a GM stand-in kit at each of the 79 kit addresses with names (`gm-kits.tsv`).
  Next: the gaps (`docs/drum-sounds-wanted.tsv`, most played first) from generated one-shots or a friend's percussion (the user,
  2026-12-19); the 45 kits without names (SFX kits at 126/8 and others) need a listen to the keyboard first. JJazzLab plays the kit pieces on a GM-mapped drum plug-in when one is
  installed (its own choice) and the rest here.
- First release with the GM set inside (2026-12-19). Percussion kits at bank 126 (the styles' PopPercKit is in 145 of them) are silent
  without the sampled kits: a GM stand-in would need the keys mapped.
- Listen to the GM stop-gap (listening page, 2026-12-18) and choose per program between the Discord bank and VSCO by ear; the
  Discord bank's Shanai (111) names no samples, its SitarSliding misses files, and a few opcodes are not played (pitcheg, eg06, fileg,
  fil_random). SF2 reads the generators of the specification but no modulators; its velocity curve is SFZ's (velocity squared).
- Notes above 95 on a Mega Voice channel (JJazzLab's note, 2026-12-18): find out whether they are pitches.
- A parameter table in the bundle for JJazzLab, as TommyFX has: today only "Mode" (Auto | Melodic | Drums).
- Interpolation: four-point Hermite now; a windowed sinc at load for unlooped samples would be cleaner.
- Streaming from disk, if the banks outgrow RAM.
- The closed program's switch-over: render TommyDrums' kits through `rompler render` and through the closed program's Sampler.cpp and compare
  (the sampling tool's playback tests can take another player).

- Sixteen parts (the user, 2026-12-18: "noe som ligner veldig mye på Kontakt/Halion", with the sixteen channels in the plug-in too):
  done in the engine (ts::Multi), the plug-in (Parts 1 | 16, outputs Part 1..16) and the program TommyRompler.exe. Open:
  - the installer: put TommyRompler.exe in, with a Start menu entry;
  - the browser (categories, types, a list; labels in the maps, `tools/make_labels.py`) is done. Open: an SFZ or SF2 loaded into a part
    from a file, as Kontakt does (the part then plays the file, not an address; kept in the project); the rack shows the bank MSB only,
    not the LSB;
  - Auto takes channel 9 as drums as well (Yamaha's styles): a plain GM file with a melody on channel 9 gets a kit. A choice per part;
  - a program change on the fly is silent until the instrument is read (a note waits for its instrument): read ahead what a song asks.

- CPU (not urgent): at 4e414ea a torture test (160 drum strokes a second, block 64) costs 1.5 % of a block in the middle, 3.3 % at 999 of
  1000, 6.4 % at worst; the closed program's old player 0.4 / 1.0 / 3.5. Next: float envelopes and gains per block.

## What sampled Yamaha voices need from the engine (measured 2026-12-18; not urgent)

The user will sample about 167 of the keyboard's voices. A survey of 2,928 factory styles (the current model, its predecessors and siblings, drums left out)
shows what playing them back takes. Done marks what the engine has today.

1. Velocity zones that choose a playing style (Mega Voice): 82 voices, 5.6 M notes, about 10 of 16 bands of 8 used per voice. A zone is
   a technique (dead, mute, slide, hammer, harmonic, short, legato, glide, shake, growl), not only louder. **Done**: lovel/hivel.
2. Noise keys from 96 up, always one-shot: 18 % of Mega Voice notes. **Done**: loop_mode=one_shot.
3. No key switches: no voice uses notes outside its range as switches. Nothing to do.
4. The ART buttons CC80/81/82 (Super Articulation 2 voices only: 4,476 / 2,154 / 144 messages in about 40 voices). Each picks an
   articulation for the next key-on or key-off: bend in fast, medium or slow, gliss, grace, shake, growl, pizzicato, staccato, trill. That
   takes legato triggers (**done**: trigger=legato) and recorded transitions chosen by a CC (missing: an SFZ locc80/hicc80 on a region,
   and a release-side articulation). A note-on while the last still sounds: 30 % of S.Art2 notes.
   **Recorded transitions, agreed with the sampling project 2026-12-26.** Built so far: the interval and the take-over (tests
   in `tests/EngineTests.cpp`); no set uses them yet, and nothing was heard. The keyboard plays a recorded
   transition when a note starts while the last key is still down: one per interval up to 12 semitones (wider, the pitch jumps at
   once), two layers by the new note's strength, and it ends the first note itself. The sets will say it like this, and the engine
   has to read it:
   - **done**: `x_lointerval` / `x_hiinterval`, semitones with a sign, this key minus the previous key; `x_interval=N` sets both. The previous
     key is the one pressed last before this one that is still down. A region with an interval never plays on a first note.
   - a key's regions: `trigger=first` for the ordinary note, and `trigger=legato` ones that together cover -127..127 (a transition
     where one is recorded, the ordinary sample again elsewhere). Not `sw_previous`: it would take a region per previous key just
     to say "the ordinary note".
   - **done**: a region chosen by an interval ends the voices of the previous key with a short fade (that voice's `off_time`),
     as the keyboard does, and that key plays no release sample when it goes up. The file is the whole new note with its own
     loop, so no crossfade between recordings.
   - **missing**: `loccN` / `hiccN` for any controller (today 64 only), at the note-on and, for `trigger=release`, at the note-off: the ART
     buttons. **Wait**: whether a press let go before the note still arms it is not measured yet.
   - not measured yet, so not to be built on: a key over two held, the pedal, and whether a note
     10-80 ms after the last key went up starts as after a long rest (it has no slide; today's "first" fits that). As built, a
     bound note takes over from the key pressed last, whatever else is held, and a key that was taken over but is still down
     counts as the previous key for the next note.
   - size: about 490 recordings a voice (47 MB as 16-bit stereo for the beginnings alone), 52 voices; the ART ones about as much again.
5. Pitch bend smooth, over the range the part sets by RPN 0. **Missing**: the range comes only from the region (bend_up/bend_down);
   RPN 101/100 + CC6/38 must set it. Pedal steel slides only by bend: about 10 bend messages per note, 48 % of its notes bound.
6. Controllers. CC11 everywhere (5 M messages): **done**. CC74 cutoff and CC71 resonance on pads and synths (0.5 M): **missing**.
   CC73 attack and CC72 release as XG envelope offsets: **missing**. CC1 modulation on organs and woodwinds: **missing**. CC64 never
   appears inside the patterns.

## What the arranger styles play, and what is missing (2026-12-18)

`docs/arranger-style-voices.tsv`: every voice on the accompaniment channels 9-16 of the keyboard's 550 factory styles, by how many styles use it
and how many notes it plays (1.77 million notes, 639 voices; read from each style's first track, names from the user's own `.ins` voice list).
The voices the player plays are not in styles and are left out (the user: "irrelevant for now").

Played already: the pianos (CFX, C7, Upright: TommyPiano), Suitcase (TommyEPiano), the organs (TommyOrgan), and the kits sampled so far
(PopDrumKit, PopPercKit, StandardKit, PowerKit1, RealDrumKit). Missing, most used first; numbers are styles:

1. **Drum kits**, quickest to sample with the sampling tool: RockDrumKit 127/8/17 (104), VintageOpenKit 127/8/74 (86), JazzBrushExpanded
   127/8/76 (83), SchlagerKit 127/0/72 (65), PopLatinKit2Comp 126/0/46 (52), EDM Kit 127/0/69 (35), JazzStickKit 127/8/78 (32),
   AfroCubanKit 126/8/42 (27).
2. **Bass**, six voices for about 340 uses: AcousticBass 8/0/16 (81), ActiveBassFingHarm 8/4/17 (61), VintageFlat 8/2/17 (59),
   ActiveBassFingHmrOn 8/3/17 (56), ActiveBassFingSlap 8/5/17 (51), VintageRound 8/1/17 (33).
3. **Electric guitar (Mega Voice)**: SolidGuitar2 8/2/3 (97), 50sVintagePick 8/6/3 (92), 60sVintage 8/10/3 (72), JazzGuitar 8/0/6 (68),
   SingleCoilGuitar 8/3/3 (39).
4. **Acoustic guitar (Mega Voice)**: NylonGuitar 8/0/0 (53), SteelGuitarTwin1/2 8/5/1, 8/6/1 (34, 28), 12StringGuitar 8/1/2 (33),
   D-FolkGuitar 8/10/1 and D&WarmFolkTwin1 8/14/1 (25 each), SteelAcousticPick 8/1/1 (25).
5. **Strings**: KinoLarge 8/2/49 (48), KinoLargeAmbiOctCb 8/5/49 (41), SeattleStrings 8/1/49 (22); ButterStrings 104/2/50 (21).
6. **Choir (Mega Voice syllables, changed inside a section)**: PopHoo, PopHaa, PopBaa, PopDoo, PopDaa 8/0/105, 100, 102, 106, 101 (44-22).
7. **Brass and saxes**: PopHorns1/2 8/1/56, 8/2/56 (49, 38), Brass 8/0/56 (37), OrchestralHorns 104/0/60 (31), SaxSection 0/116/66
   (27), TenorSax 8/0/82 (22).
8. **Pads and synths**: 165 voices, none in more than 22 styles (PremiumPad 104/0/51).

A Mega Voice is one voice with its playing techniques in velocity zones, and noises above key 95. Only a sample set of the keyboard's voice
itself plays that faithfully; a free stand-in plays the notes. Until then: GM sounds by category (SF2 reader and GeneralUser GS, above).


## Far ahead: HALion as an export target (2026-12-19, not now)

The engine stays here. HALion would only be an extra place to play the same voices, for people who want its effects and editing.
- What the Lua API (HALion 7, not the free Sonic) gives: `Program()`, `Layer()`, `Zone()`, `zone:setParameter("SampleOsc.Filename" / Rootkey / loop)`,
  round robin via the "Layer Alternate" MIDI module, `savePreset(file, layer, "H7"|"HS", "program")`. File access only under Documents\Steinberg.
- The plan if it comes: a Python step turns each SFZ into a table and FLAC into WAV; a Lua script in HALion builds one program per voice.
- Holes: `savePreset` saves a layer or program, never a multi (Slot Rack); no documented way to set a slot's MIDI channel from a script;
  no command line, so no headless render for tests; Library Creator (VST Sound) has no script API; SFZ import and FLAC likely unsupported.
- Bank/program select by MSB/LSB would have to be rewritten in Lua.

## One file per voice instead of hundreds (not now, 2026-12-22)
A voice of 200-900 small FLAC files costs per file on first read (opening; the virus scanner's look at each new file), not per MB.
Reading a voice's files on several threads (Player::load) took a kit from 518 to 88 ms and five voices to about 0.5 s, with the files in
the OS cache. If first reads are still slow, the next step needs no engine change: the packer writes one FLAC per voice and the SFZ
gives each region its `offset=`/`end=` in it (SFZ has both opcodes; Kontakt's "monoliths" are the same idea). Cost: a voice is then one
large file to decode whole, and a re-cut of one note rewrites the whole file. Streaming from disk (Kontakt's DFD: a preload of each
sample's start in memory, the rest read as it plays) is the other known way; it is much more code and not needed while voices fit in memory.

## Transitions: what the second probe showed (SoundFreeze, 2026-12-27; details in its TODO.md)
- [x] Keys less than 60 ms apart are a chord and all sound (2026-12-27, measured by SoundFreeze: tenor sax chord at 60, transition from 70; trumpet and violin chord at 50, transition from 60; one take each).
- As built: the key pressed last is the previous one; a pedal-held note is not (the key must be down). No rule yet for a key let go over a
  held one (the held one sounds again, not with its attack), for short gaps, or for ART1/ART2 (pressed before the note: latched for it).
- [ ] Before voices with transitions go into an installer: tell the JJazzLab fork which they are, and let it test. Its styles play chords on some of these parts, and a slow strum (over 60 ms) on held notes could be taken for a transition.

## LE in mono, the width put back at playing (heard, built and installed 2026-12-30)

The user compared original stereo with the mono sum through a widener on two pads, a piano, two string and two brass sounds: the
difference is audible but has no musical meaning, so LE can be mono for most sounds. What was liked: a side made of the mid above
200 Hz through three all-passes (4.7, 7.9, 12.3 ms; gains 0.6, 0.55, 0.5), added and subtracted, so the mono sum is unchanged. The
amount 0.45 was too narrow (-7 dB side against mid; the brass samples have about -1 dB), 0.9 was "much better". TommyFX's Dimension
suits strings, pads and piano, not brass. Drum kits were not tried.
The user's rule the same day: Dimension is tolerated on everything except piano, bass and solo instruments (and, heard earlier,
brass: ask). Drum kits MUST stay stereo.
Answer (2026-12-30): brass gets the weak one tested last, Dimension at 15 % (with the wide widener, 0.9). Build after the
MIDI recording is over, without installing.
SmoothBrass confirmed by ear: wide widener + Dimension 15 % (version H).
Then the same day: bass gets no widener either (nothing at all). Built into engine/Width.h and tools/make_le.py recipe().

The laptop's GM banks (GM, VSCO) get the same, with `make_le.py --bank` (the user, 2026-12-30); FluidR3 is an .sf2 and stays stereo.
Each stereo voice is fitted after it is made (rompler renders it and the original): the recipe's width is the most it gets, less where
the original was narrower, and amplitude= in <global> gives it the original's level (strings were 2.9 dB too soft, measured).
Six GM instruments keep their loops in the WAVs, which Ogg drops: the LE .sfz says them (held notes checked, same as the originals).
