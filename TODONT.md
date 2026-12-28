# Tried and dropped

## sfizz as the engine

**Verdict: no** (2026-12-18, the user). The user wants our own sampler, which a closed program of the user's, to be sold, can take in
under its own licence; sfizz (BSD-2) would have done the SFZ part, but not SF2, not the GM/XG layer, and not the arranger keyboard's layer. Its source is
kept at `../../ext/sfizz-src` to learn from.

## Musyng Kite as a sound bank

**Verdict: no** (2026-12-18). Its licence reads differently in each source (CC BY-SA, personal use only, non-commercial), and its author says
it is compiled from other people's banks. Nothing from it may ship.

## `melodic * * N` lines in the shipped GM maps, for banks no map names

**Verdict: no** (2026-12-25; not built, decided from the lookup). It would give every unknown bank a sound without touching the engine:
the map format already takes a star for the MSB. Why not: a star line names a file, so an unknown bank would always play the shipped GM
set, also where the user's own library has the sound at bank 0. With the rule in `Library::entryFor` (an unnamed bank plays what bank 0
plays for the program) three of the eleven stand-in parts of two test files, one numbered as GS and one as GM2, came from the user's own
sampled voices (0/0/12, 0/0/4, 0/0/89) and the rest from the GM set. It would also be three generated maps to keep in step (`make_gm_map.py`, `make_fluid_map.py`, the VSCO
map) instead of one rule with a test.

## Swirly Drums (Karoryfer, CC0) for the brush kits

**Verdict: no** (2026-12-19, the user, by ear). The only freely licensed brush kit we found (CC0, SFZ, 2.6 GB with several mics;
free jazz kits otherwise are played with sticks: Virtuosity Drums, or not sorted: a Freesound jazz-bar kit). Four of the keyboard's brush styles
(CoolJazzClub, BigBandBallad, SlowFoxtrot1, BossaBrazil), drums only, keys translated by name (swirl and long sweeps to its slow stir,
short ones to the fast stir, pressed to dig, edge to rim): "Veldig underlige greier. Ingen egentlig basstromme? Og noe rart etter
skarptromme-slaget"; foxtrot "helt ubrukelig", bossa "useless". Why: it is a punk/indie kit; its stirs are triggered by the hits and
shaped by CC-driven envelopes (`ampeg_*_oncc`, `ampeg_*cc`), which our engine does not play, so the stir rings after every snare hit;
and a 2-minute load for one kit. What we do instead: the GM stand-in leaves sweeps and swirls out and plays a brush stroke as the snare
10 dB down (`make_gm_pack.py`). Real brushes: MODO DRUM (the JJazzLab fork) or a recording of the user's friend.

## `sw_previous` for recorded transitions (a slide or a run from one note into the next)

**Verdict: no** (2026-12-26, agreed with the sampling project before anything was recorded). `sw_previous` is the standard opcode
for "the last key was this one", so it will be proposed again. Why not: the ordinary note must not sound together with its
transition, so the ordinary regions become `trigger=first`, and then every bound note needs a `trigger=legato` region of its own,
also where no transition is recorded (the same key again, more than an octave away, intervals left out). `sw_previous` names one
key, so that is a region for each previous key: about a hundred lines for every key just to say "play the ordinary note", and
again for each strength. An interval with a range says it in one region per key zone (`x_lointerval=13 x_hiinterval=127`), and one
recording can serve a zone of keys. What it costs: another SFZ player ignores `x_` opcodes and would play every transition of a
key at once. Our sets are played by this engine only; reading `sw_previous` as well would be one comparison, should a set from
elsewhere need it.

## Several instruments kept ready on one channel, for a part that changes voice between a style's sections

**Verdict: not built** (2026-12-26, the user). An arranger style's sections may select voices of their own on a channel: in more
than half of the keyboard's factory styles some channel plays several voices over its sections. The engine holds one instrument
a channel. A program change in the middle of a song works, but with a hole: the new instrument is read on the loader thread (about
9 ms when its samples are still in the pool, about 0.7 s when not), notes that come before it is taken up are not played, and the
notes still sounding are cut when it is. The idea was a channel that keeps several instruments ready, changes at once, and lets
the old voice ring out. Why not: the sampler cannot know which voices a song is going to ask for, so the host would have to name
them ahead, and a host that knows them can as well give each voice a track of its own. That is what the user's closed program
does: one track, with its own copy of the plug-in, for each voice. Copies are cheap here (the sample pool is shared within the
process, and a copy reads nothing until it is asked for a sound). The JJazzLab fork has one plug-in for each of sixteen MIDI
channels and no room for that; the user's leaning the same day is that it ignores the changes for now and plays one voice a part.

## Resampling the shipped GM library while it loads

**Verdict: replaced** (2026-12-28). The GM pack's sources are mostly 44.1 kHz and the hosts run at 48 kHz, so every load resampled
every loopless file, on one thread: 3.6–5 s for a VSCO instrument, 6–8 s for a GM drum kit, against under 0.25 s with no resampling.
The files were in the disk cache; reading was not the cost. Spreading the resampling over the cores was proposed instead and not built:
`tools/make_gm_pack.py` now makes the loopless files 48 kHz once and moves `offset` and `end` with them. Looped files and the
SoundFont are left alone. A 44.1 kHz host still resamples at load.
