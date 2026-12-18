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
