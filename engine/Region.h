// SPDX-License-Identifier: MIT
// Region.h - one sample and when and how it plays: what an SFZ <region> says, and what an SF2 zone will say.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ts
{
enum class Trigger { Attack, Release, First, Legato };
enum class LoopMode { Default, NoLoop, OneShot, Continuous, Sustain }; // Default: as the sample file says
enum class OffMode { Fast, Normal };

struct Region
{
    std::string sample; // a full path with '/', or "*sine" and the like for the built-in sounds

    // when it plays
    int lokey = 0, hikey = 127, lovel = 1, hivel = 127;
    int swLokey = -1, swHikey = -1, swLast = -1, swDown = -1, swUp = -1; // keyswitches; -1 is none
    int seqLength = 1, seqPosition = 1;
    bool seqRandom = false; // x_seq_random: the positions in chance order, never the same twice running
    // x_lointerval, x_hiinterval, x_interval: semitones from the previous key to this one, the previous key being the one pressed last
    // before this that is still down. A recorded transition (a slide or a run from one note into the next). A region with an interval
    // never plays on a first note, and it takes over from the previous key: that key's sound ends, as on the arranger keyboard.
    bool byInterval = false;
    int loInterval = -127, hiInterval = 127;
    double lorand = 0, hirand = 1;
    Trigger trigger = Trigger::Attack;
    int group = 0, offBy = 0;
    OffMode offMode = OffMode::Fast;
    double offTime = 0.006;
    int locc64 = 0, hicc64 = 127; // the sustain pedal, as some release samples ask

    // pitch
    int keycenter = 60, transpose = 0;
    double tune = 0, keytrack = 100; // cents, cents a key
    int bendUp = 200, bendDown = -200;  // cents at full bend

    // level
    double volume = 0, amplitude = 100, pan = 0, width = 100, position = 0; // dB, %, -100..100
    double ampVeltrack = 100;
    std::vector<std::pair<int, double>> ampVelcurve; // amp_velcurve_N: velocity, gain 0..1
    double rtDecay = 0;                              // a release sample: dB less each second the key was down

    // the amplitude envelope, seconds and %
    double ampDelay = 0, ampAttack = 0, ampHold = 0, ampDecay = 0, ampSustain = 100, ampRelease = 0.001;
    double ampVel2Attack = 0, ampVel2Decay = 0, ampVel2Release = 0, ampVel2Sustain = 0;

    // the sample: frames
    int64_t offset = 0, end = -1;
    LoopMode loopMode = LoopMode::Default;
    int64_t loopStart = -1, loopEnd = -1; // -1: as the sample file says

    // a filter: none when cutoff is 0
    enum class Filter { LowPass2, LowPass1, HighPass2, HighPass1, BandPass2 };
    Filter filter = Filter::LowPass2;
    double cutoff = 0, resonance = 0, filKeytrack = 0, filVeltrack = 0; // Hz, dB, cents a key, cents
    int filKeycenter = 60;

    // a vibrato and a tremolo, as SF2 has them
    double pitchLfoDelay = 0, pitchLfoFreq = 0, pitchLfoDepth = 0; // seconds, Hz, cents
    double ampLfoDelay = 0, ampLfoFreq = 0, ampLfoDepth = 0;       // dB

    std::string label; // group_label or the SF2 instrument, for people
};
} // namespace ts
