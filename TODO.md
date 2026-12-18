# Open

- Melodic sound for the rest of GM: read SF2 directly (GeneralUser GS, permissive; FluidR3_GM, MIT), as a library like the maps.
  Today only VSCO's instruments sound (`library/gm-vsco.tsv`): bass, guitars, organs, pads and synths are silent.
- Yamaha's own banks (MSB 8, 104 ...): a map from each Genos voice to an instrument, made from the Data List (a closed program of the user's has tables);
  a map line "same <msb> <lsb> <program> as <msb> <lsb> <program>" would let it point at GM programs.
- Notes above 95 on a Mega Voice channel (JJazzLab's note, 2026-12-18): find out whether they are pitches.
- A parameter table in the bundle for JJazzLab, as TommyFX has: today only "Mode" (Auto | Melodic | Drums).
- Interpolation: four-point Hermite now; a windowed sinc at load for unlooped samples would be cleaner.
- Streaming from disk, if the banks outgrow RAM. A panel; today the host's generic one.
- The closed program's switch-over: render TommyDrums' kits through `rompler render` and through the closed program's Sampler.cpp and compare
  (the sampling tool's playback tests can take another player).

- CPU (not urgent): at 4e414ea a torture test (160 drum strokes a second, block 64) costs 1.5 % of a block in the middle, 3.3 % at 999 of
  1000, 6.4 % at worst; the old a closed program of the user's player 0.4 / 1.0 / 3.5. Next: float envelopes and gains per block.

## What the Genos styles play, and what is missing (2026-12-18)

`docs/genos-style-voices.tsv`: every voice on the accompaniment channels 9-16 of the 550 Genos factory styles, by how many styles use it
and how many notes it plays (1.77 million notes, 639 voices; read from each style's first track, names from the user's `genos103.ins`).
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

A Mega Voice is one voice with its playing techniques in velocity zones, and noises above key 95. Only a sample set of the Genos voice
itself plays that faithfully; a free stand-in plays the notes. Until then: GM sounds by category (SF2 reader and GeneralUser GS, above).

