# Effects the factory styles put on electric guitar parts

Made 2026-12-20 from 4,797 styles (Genos, Genos2, Tyros5, Tyros4, PSR-SX900, PSR-SX920, PSR-S970, PSR-S975, PSR-A5000): each style's XG insertion
effect blocks (`43 1n 4C 03 nn 00` type, `4C 03 nn 0C` part) at the moment they are assigned to a part whose voice is in the E.Guitar category
(the user's genos103.ins). Counts: `tools/guitar_fx.py` (writes gtrfx.json); names from the keyboard's Data List.

- **8,374 electric guitar parts; 2,829 of them (34 %) get an insertion effect from the style.** The other 66 % set none in the style.
- Caveat: a part the style sets no effect for may still get the voice's own effect on the keyboard (the Voice Set). This list does not show that.

## By effect (parts, styles)

| Code (MSB/LSB) | Effect | Parts | Styles | Share |
|---|---|---|---|---|
| 95/32 | Multi FX Distortion Solo | 209 | 168 | 7.4 % |
| 98/17 | V Distortion Clean 1 | 194 | 173 | 6.8 % |
| 99/33 | US Combo Rich Clean | 194 | 180 | 6.8 % |
| 104/32 | Boutique DC Clean | 189 | 180 | 6.7 % |
| 103/35 | Tweed Guy Clean | 158 | 152 | 5.6 % |
| 97/32 | British Combo Classic | 147 | 147 | 5.2 % |
| 75/27 | Stereo Amp Sim Clean | 115 | 115 | 4.0 % |
| 100/33 | Jazz Combo Warm Chorus | 113 | 102 | 4.0 % |
| 95/36 | Multi FX Oldies Delay | 88 | 86 | 3.1 % |
| 99/34 | US Combo Thin Clean | 82 | 77 | 2.9 % |
| 98/16 | V Distortion Twin | 75 | 74 | 2.6 % |
| 105/32 | Y-Amp Live Clean | 58 | 58 | 2.0 % |
| 95/37 | Multi FX Vintage Echo | 58 | 57 | 2.0 % |
| 99/35 | US Combo Crunch | 58 | 54 | 2.0 % |
| 95/35 | Multi FX Crunch Wah | 57 | 57 | 2.0 % |
| 96/34 | Small Stereo Vintage Amp | 56 | 56 | 2.0 % |
| 104/33 | Boutique DC Dirty | 56 | 52 | 2.0 % |
| 64/0 | Thru (no effect) | 49 | 43 | 1.7 % |
| 102/33 | British Lead Drive | 46 | 43 | 1.6 % |
| 100/32 | Jazz Combo Basic | 45 | 43 | 1.6 % |
| 125/1 | VCM Pedal Wah Basic | 35 | 35 | 1.2 % |
| 104/34 | Boutique DC Blues | 33 | 26 | 1.2 % |
| 104/35 | Boutique DC Classic | 33 | 31 | 1.2 % |
| 103/36 | Tweed Guy Vintage | 32 | 32 | 1.1 % |
| 98/24 | V Distortion Metal | 32 | 32 | 1.1 % |
| 105/35 | Y-Amp Modern Lead | 31 | 28 | 1.1 % |
| 95/33 | Multi FX Distortion Basic | 29 | 26 | 1.0 % |
| 101/33 | US High Gain Riff | 29 | 27 | 1.0 % |
| 98/18 | V Distortion Crunch | 26 | 25 | 0.9 % |
| 101/32 | US High Gain Dirty | 24 | 22 | 0.8 % |
| 83/39 | Uni Comp Guitar Electric | 22 | 22 | 0.8 % |
| 105/33 | Y-Amp British Crunch | 20 | 18 | 0.7 % |
| 98/20 | V Distortion Classic Soft | 19 | 19 | 0.7 % |
| 76/32 | Presence Clearly Natural | 18 | 17 | 0.6 % |
| 98/19 | V Distortion Edgy | 17 | 17 | 0.6 % |
| 99/32 | US Combo Twin | 16 | 16 | 0.6 % |
| 103/32 | Tweed Guy Warm Bass | 16 | 16 | 0.6 % |
| 75/28 | Stereo Amp Sim Blues | 16 | 16 | 0.6 % |
| 101/34 | US High Gain Burn | 16 | 16 | 0.6 % |
| 102/34 | British Lead Gainer | 16 | 16 | 0.6 % |
| 108/0 | ? | 15 | 15 | 0.5 % |
| 95/34 | Multi FX Overdrive Chorus | 14 | 13 | 0.5 % |
| 106/32 | ? | 13 | 11 | 0.5 % |
| 106/34 | ? | 13 | 13 | 0.5 % |
| 97/34 | British Combo Custom | 12 | 12 | 0.4 % |

## By voice (the 4 most used effects; * = sampled by soundfreeze)

| Voice | Parts with an effect | Most used |
|---|---|---|
| 8/2/3 SolidGuitar2 * | 765 | US Combo Rich Clean (102), V Distortion Clean 1 (69), Boutique DC Clean (59), Multi FX Distortion Solo (47) |
| 8/6/3 50sVintagePick * | 616 | Multi FX Distortion Solo (53), V Distortion Clean 1 (47), US Combo Rich Clean (35), Boutique DC Clean (34) |
| 8/0/6 JazzGuitar * | 397 | British Combo Classic (76), Stereo Amp Sim Clean (53), Boutique DC Clean (42), Tweed Guy Clean (37) |
| 8/10/3 60sVintage * | 297 | Multi FX Distortion Solo (44), Tweed Guy Clean (28), Boutique DC Classic (22), Boutique DC Clean (22) |
| 8/3/3 SingleCoilGuitar * | 295 | Jazz Combo Warm Chorus (29), V Distortion Twin (21), Multi FX Oldies Delay (19), Multi FX Crunch Wah (18) |
| 8/4/3 50sVintageFinger * | 101 | Jazz Combo Warm Chorus (14), V Distortion Clean 1 (9), Multi FX Oldies Delay (8), US Combo Rich Clean (7) |
| 8/8/3 SlapAmpGuitar * | 101 | V Distortion Clean 1 (17), Multi FX Distortion Solo (13), British Lead Drive (11), V Distortion Metal (9) |
| 8/7/3 50sVintageSlap * | 47 | US High Gain Solo (5), V Distortion Metal (5), Small Stereo Vintage Amp (4), Tweed Guy Clean (3) |
| 8/0/3 CleanGuitar * | 44 | 124/4 (6), Stereo Amp Sim Clean (6), Jazz Combo Warm Chorus (6), Tweed Guy Clean (5) |
| 8/1/3 SolidGuitar1 | 37 | US Combo Rich Clean (6), Stereo Amp Sim Clean (4), V Distortion Clean 1 (4), Jazz Combo Warm Chorus (3) |
| 104/25/27 PedalSteel | 21 | Thru (no effect) (5), Boutique DC Clean (3), Jazz Combo Warm Chorus (3), Presence Crispy Thin (2) |
| 0/115/27 PedalSteel | 18 | Stereo Amp Sim Clean (5), V Distortion Clean 1 (5), British Combo Classic (4), Multi FX Oldies Delay (2) |
| 8/36/3 PedalSteel | 16 | US Combo Rich Clean (5), US Combo Thin Clean (4), Multi FX Vintage Echo (4), Tweed Guy Warm Bass (3) |
| 8/5/3 50sVintageFingerSlap | 14 | US Combo Thin Clean (3), Boutique DC Dirty (3), V Distortion Twin (3), US Combo Rich Clean (2) |
| 8/0/5 DistortionGuitar | 12 | Boutique DC Blues (2), Thru (no effect) (2), US High Gain Dirty (2), British Lead Hard (2) |
| 8/53/3 LightChorus | 12 | 108/0 (8), 78/16 (3), VCM Pedal Wah Basic (1) |
| 8/61/3 PedalSteelGuitar * | 9 | Boutique DC Clean (3), Tweed Guy Clean (2), Multi FX Vintage Echo (2), Boutique DC Blues (1) |
| 0/115/28 50sVintageMute | 7 | 101/0 (4), 105/16 (3) |
| 8/38/5 StageLead | 7 | 108/0 (5), 78/16 (2) |
| 8/0/4 OverdriveGuitar | 6 | Boutique DC Blues (6) |
| 8/11/3 60sVintageSlap | 5 | Multi FX Distortion Solo (5) |
| 0/119/28 MutedGuitar | 3 | Stereo Amp Sim Solid (2), 78/16 (1) |
| 0/117/27 60sCleanGuitar | 3 | Small Stereo Vintage Amp (1), Stereo Amp Sim Clean (1), US Combo Rich Clean (1) |
| 104/1/26 LoungeGuitar | 2 | 105/17 (2) |
| 0/0/28 Muted Guitar | 2 | US Combo Rich Clean (2) |
| 0/0/30 Distortion Guitar | 1 | Multi FX Crunch Wah (1) |
| 8/35/6 JazzGuitarSmooth | 1 | Jazz Combo Basic (1) |
| 8/52/3 PedalSteelAmp | 1 | US Combo Thin Clean (1) |
| 8/40/3 VintageAmp | 1 | 99/16 (1) |
| 0/118/28 DynamicMute | 1 | 124/16 (1) |
