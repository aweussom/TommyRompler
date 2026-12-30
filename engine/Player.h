// SPDX-License-Identifier: MIT
// Player.h - plays one instrument: its regions, chosen by key, velocity, keyswitch, round robin and chance; voices with an envelope,
// a filter, a vibrato; the sustain pedal, pitch bend and the channel's volume, expression and pan.
//
// Threads: load() and prepare() before playing, or with the audio stopped; everything else on the audio thread, which allocates nothing.
#pragma once

#include "Samples.h"
#include "Sfz.h"
#include "Width.h"

#include <array>
#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace ts
{
class Player
{
public:
    static constexpr int kVoices = 128; // enough (the closed program's measure); the newest takes the oldest released, then the oldest

    /** Finds every region's sample. Returns what went wrong; the regions whose sample is there still play. */
    std::vector<std::string> load (const Instrument& instrument, SamplePool& pool);
    /** The output rate and the longest block render() is given. */
    void prepare (double rate, int maxBlock);

    void noteOn (int key, int velocity); // velocity 1..127; 0 is a note-off
    void noteOff (int key);
    void controller (int number, int value);
    void pitchBend (int value); // 0..16383, 8192 is none
    void allNotesOff();         // as if every key and the pedal were let go
    void allSoundOff();         // silence at once
    void resetControllers();
    /** A gain for one key, for every region it plays: a drum kit's levels set from outside. 1 is none. */
    void setKeyGain (int key, float gain) { keyGain_[size_t (key & 127)] = gain; }
    /** Semitones added to one key's pitch (a drum kit's coarse and fine tuning). 0 is none. */
    void setKeyPitch (int key, float semitones) { keyPitch_[size_t (key & 127)] = semitones; }
    /** Where one key sounds, -1 left to 1 right, replacing the instrument's own place; kKeyPanOwn leaves it, kKeyPanRandom is
        anywhere, chosen per note. A stereo sample is moved by balance, from where its two sides put it. */
    static constexpr float kKeyPanOwn = -2, kKeyPanRandom = 2;
    void setKeyPan (int key, float pan) { keyPan_[size_t (key & 127)] = pan; }
    /** The keys it plays; a note outside is left out (set before it plays: the library's "keys" for its address). */
    void setKeys (int low, int high) { keyLow_ = low; keyHigh_ = high; }

    /** Adds n frames of sound to l and r. */
    void render (float* l, float* r, int n);
    int voicesSounding() const;
    size_t regionCount() const { return regions_.size(); }

private:
    struct Loaded
    {
        Region r;
        std::shared_ptr<const Sample> sample, source; // what plays (an unlooped one at the output's rate), and as read
        double scale = 1;                              // frames played per frame read: offset and end were given in the latter
        LoopMode mode = LoopMode::NoLoop;
        int64_t loopStart = 0, loopEnd = 0, end = 0; // frames, inclusive
        int sequence = 0;                            // notes it was eligible for, for round robin
        double angle = 0.7853981633974483;           // where a stereo sample sits, as an equal-power angle (pi/4 the centre)
    };
    enum class Stage { Delay, Attack, Hold, Decay, Sustain, Release, Done };
    struct Voice
    {
        const Loaded* region = nullptr;
        int key = 0, velocity = 0;
        bool keyDown = false, pedalHeld = false, released = false;
        uint64_t started = 0; // the player's clock when it began
        double position = 0, ratio = 1;
        double bend = 0;       // the wheel as it stood when the note was let go, once bendHeld
        bool bendHeld = false; // a note let go keeps its bend: what the wheel does next is for the notes after it
        double env = 0, envStep = 0, envMul = 1, sustain = 1, stageLeft = 0;
        Stage stage = Stage::Done;
        float gainL = 1, gainR = 1;
        double cutoff = 0;
        double s1[2] {}, s2[2] {}; // the filter's state
        double lfoPhase = 0, lfoAge = 0;
    };

    void start (const Loaded& region, int key, int velocity, double gain);
    void release (Voice& v);
    void holdBend (Voice& v);
    void shutOff (Voice& v);    // ended by another note: its own release, or its off_time
    void takeOver (int key);    // a transition into another key ends this one's sound
    void releaseKey (int key);
    void enter (Voice& v, Stage stage);
    void renderVoice (Voice& v, float* l, float* r, int n);
    double velocityGain (const Region& r, int velocity) const;
    float read (const Voice& v, int channel, int64_t i) const;
    Voice& freeVoice();

    std::vector<Loaded> regions_;
    SamplePool* pool_ = nullptr;
    std::array<Voice, kVoices> voices_ {};
    std::array<bool, 128> keyDown_ {};
    std::array<uint64_t, 128> keyTime_ {};  // when each key went down
    std::array<uint64_t, 128> keyOrder_ {}; // and in which order: two keys of the same moment still have a first and a second
    uint64_t order_ = 0;
    std::array<bool, 128> takenOver_ {};    // a transition took this key's sound over: its note-off plays no release sample
    std::array<int, 128> keyVelocity_ {};
    std::array<int, 128> lastRandomPosition_ {}; // x_seq_random: the position each key played last
    std::array<float, 128> keyGain_ = [] { std::array<float, 128> g {}; g.fill (1.0f); return g; }();
    std::array<float, 128> keyPitch_ {};
    std::array<float, 128> keyPan_ = [] { std::array<float, 128> g {}; g.fill (kKeyPanOwn); return g; }();
    int keyLow_ = 0, keyHigh_ = 127;
    int lastSwitch_ = -1, defaultSwitch_ = -1;
    double rate_ = 48000;
    uint64_t clock_ = 0;
    std::minstd_rand random_ { 1 };
    // the channel
    int cc64_ = 0;
    double bend_ = 0;                     // -1..1
    std::array<bool, 128> pedalKeys_ {}; // let go while the pedal held them
    double volume_ = 1, expression_ = 1, pan_ = 0; // targets
    double volumeNow_ = 1, panNow_ = 0;            // where the ramp is
    std::vector<float> scratch_[2];
    Width width_; // of the instrument's own sound, before the channel's volume and pan
};
} // namespace ts
