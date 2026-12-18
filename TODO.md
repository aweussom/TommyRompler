# Open

- The GM/XG layer: 16 channels (a Player each), bank MSB/LSB and program to an instrument (the Yamaha address first, then the GM program),
  drums on 9 and 10, GM System On, CC121, 7, 10, 91, 93, the XG drum-setup level SysEx (internal layer). The JJazzLab session will capture a
  whole Genos style (all eight parts, both with Yamaha addresses and with GM stand-ins) for testing.
- SF2: read it directly, so GeneralUser GS and FluidR3 need no conversion.
- A GM map: VSCO for the orchestra, a GM bank for the rest.
- Interpolation: four-point Hermite now; a windowed sinc at load for unlooped samples (the closed program's sampler does this) would be cleaner.
- Streaming from disk, if the orchestral banks outgrow RAM.
- A panel; today the host's generic one.
- Upright for TommyTiano: Kawai or one of VSCO's, by ear (listening page).
