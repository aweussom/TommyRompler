# Tried and dropped

## sfizz as the engine

**Verdict: no** (2026-12-18, the user). The user wants our own sampler, which a closed program of the user's, to be sold, can take in
under its own licence; sfizz (BSD-2) would have done the SFZ part, but not SF2, not the GM/XG layer, and not the arranger keyboard's layer. Its source is
kept at `../../ext/sfizz-src` to learn from.

## Musyng Kite as a sound bank

**Verdict: no** (2026-12-18). Its licence reads differently in each source (CC BY-SA, personal use only, non-commercial), and its author says
it is compiled from other people's banks. Nothing from it may ship.

## Swirly Drums (Karoryfer, CC0) for the brush kits

**Verdict: no** (2026-12-19, the user, by ear). The only freely licensed brush kit we found (CC0, SFZ, 2.6 GB with several mics;
free jazz kits otherwise are played with sticks: Virtuosity Drums, or not sorted: a Freesound jazz-bar kit). Four of the keyboard's brush styles
(CoolJazzClub, BigBandBallad, SlowFoxtrot1, BossaBrazil), drums only, keys translated by name (swirl and long sweeps to its slow stir,
short ones to the fast stir, pressed to dig, edge to rim): "Veldig underlige greier. Ingen egentlig basstromme? Og noe rart etter
skarptromme-slaget"; foxtrot "helt ubrukelig", bossa "useless". Why: it is a punk/indie kit; its stirs are triggered by the hits and
shaped by CC-driven envelopes (`ampeg_*_oncc`, `ampeg_*cc`), which our engine does not play, so the stir rings after every snare hit;
and a 2-minute load for one kit. What we do instead: the GM stand-in leaves sweeps and swirls out and plays a brush stroke as the snare
10 dB down (`make_gm_pack.py`). Real brushes: MODO DRUM (the JJazzLab fork) or a recording of the user's friend.
