// SPDX-License-Identifier: MIT
#include "Player.h"

#include <atomic>
#include <thread>

#include <algorithm>
#include <cmath>

namespace ts
{
namespace
{
// A draw in [0, 1) from the generator, worked out here: std::minstd_rand is the same everywhere, but the standard's distributions
// are not (MSVC's and libc++'s give other numbers), and the same song must pick the same samples on Windows and on a tablet.
double unit (std::minstd_rand& r) { return double (r() - std::minstd_rand::min()) / (double (std::minstd_rand::max() - std::minstd_rand::min()) + 1.0); }
} // namespace

namespace
{
constexpr double kPi = 3.14159265358979323846;
constexpr double kShortestRelease = 0.005; // shorter, and a note-off clicks
constexpr double kSilent = 1e-5;           // -100 dB: the voice is done
constexpr int kChunk = 128;                // the bend, the vibrato and the filter are set anew this often

double fromDb (double db) { return std::pow (10.0, db / 20.0); }

/** Four-point Hermite: between b and c, a before them, d after. */
inline float hermite (float a, float b, float c, float d, float t)
{
    const float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
    return ((c3 * t + c2) * t + c1) * t + b;
}
} // namespace

std::vector<std::string> Player::load (const Instrument& instrument, SamplePool& pool)
{
    std::vector<std::string> errors (instrument.errors.begin(), instrument.errors.end());
    allSoundOff();
    pool_ = &pool;
    width_.set (instrument.width, instrument.dimension);
    regions_.clear();
    regions_.reserve (instrument.regions.size());
    // the files first, on several threads: on an SSD a voice's hundreds of small files cost per file (opening, the virus scanner), not
    // per MB, and decoding them is work for every core (2026-12-22: 3.4 ms a file on one thread, 0.65 on eight). Then the regions, in order
    std::vector<std::string> paths;
    for (const auto& r : instrument.regions)
        paths.push_back (r.sample);
    std::sort (paths.begin(), paths.end());
    paths.erase (std::unique (paths.begin(), paths.end()), paths.end());
    std::vector<std::shared_ptr<const Sample>> read (paths.size());
    std::vector<std::string> readErrors (paths.size());
    {
        std::atomic<size_t> next { 0 };
        auto work = [&] {
            for (size_t i; (i = next++) < paths.size();)
                read[i] = pool.get (paths[i], readErrors[i]);
        };
        const size_t helpers = std::min<size_t> ({ 7, std::max (1u, std::thread::hardware_concurrency()) - 1, paths.size() / 8 });
        std::vector<std::thread> threads;
        for (size_t t = 0; t < helpers; ++t)
            threads.emplace_back (work);
        work(); // this thread too
        for (auto& t : threads)
            t.join();
    }
    for (const auto& r : instrument.regions)
    {
        const size_t at = size_t (std::lower_bound (paths.begin(), paths.end(), r.sample) - paths.begin());
        std::string error = readErrors[at];
        auto sample = read[at];
        if (sample == nullptr)
        {
            errors.push_back (error);
            continue;
        }
        Loaded l;
        l.r = r;
        l.sample = l.source = sample;
        l.end = r.end >= 0 ? std::min<int64_t> (r.end, sample->frames - 1) : sample->frames - 1;
        l.loopStart = r.loopStart >= 0 ? r.loopStart : sample->loopStart;
        l.loopEnd = r.loopEnd >= 0 ? r.loopEnd : sample->loopEnd;
        const bool hasLoop = l.loopStart >= 0 && l.loopEnd > l.loopStart && l.loopEnd <= l.end;
        l.mode = r.loopMode == LoopMode::Default ? (hasLoop ? LoopMode::Continuous : LoopMode::NoLoop) : r.loopMode;
        if ((l.mode == LoopMode::Continuous || l.mode == LoopMode::Sustain) && !hasLoop)
            l.mode = LoopMode::NoLoop;
        if (sample->channels > 1) // where its two sides put it: the first 0.3 s from the start it plays from
        {
            double sl = 0, sr = 0;
            const int64_t a = std::clamp<int64_t> (r.offset, 0, l.end), b = std::min<int64_t> (l.end, a + int64_t (0.3 * sample->rate));
            for (int64_t i = a; i <= b; ++i)
            {
                sl += double (sample->at (0, i)) * sample->at (0, i);
                sr += double (sample->at (1, i)) * sample->at (1, i);
            }
            if (sl + sr > 0)
                l.angle = std::atan2 (std::sqrt (sr), std::sqrt (sl));
        }
        regions_.push_back (std::move (l));
    }
    defaultSwitch_ = lastSwitch_ = instrument.swDefault;
    return errors;
}

void Player::prepare (double rate, int maxBlock)
{
    rate_ = rate;
    // an unlooped sample is made at the output's rate once, by a long sinc: at its own pitch it then plays as recorded
    for (auto& l : regions_)
        if (pool_ != nullptr && (l.mode == LoopMode::NoLoop || l.mode == LoopMode::OneShot) && l.source->rate != rate)
        {
            const int64_t end = l.r.end >= 0 ? std::min<int64_t> (l.r.end, l.source->frames - 1) : l.source->frames - 1;
            l.sample = pool_->atRate (l.r.sample, l.source, rate);
            l.scale = rate / l.source->rate;
            l.end = std::min<int64_t> (int64_t (std::llround ((end + 1) * l.scale)) - 1, l.sample->frames - 1);
        }
        else if (l.sample != l.source && l.source->rate == rate)
        {
            l.sample = l.source;
            l.scale = 1;
            l.end = l.r.end >= 0 ? std::min<int64_t> (l.r.end, l.source->frames - 1) : l.source->frames - 1;
        }
    for (auto& s : scratch_)
        s.assign (size_t (std::max (maxBlock, kChunk)), 0.0f);
    width_.prepare (rate);
    allSoundOff();
    resetControllers();
    volumeNow_ = volume_ * expression_;
    panNow_ = pan_;
}

double Player::velocityGain (const Region& r, int velocity) const
{
    double curve;
    if (!r.ampVelcurve.empty())
    {
        // the points given, with 0 at 0 and 1 at 127 unless said otherwise, straight lines between
        std::vector<std::pair<int, double>> points { { 0, 0.0 } };
        points.insert (points.end(), r.ampVelcurve.begin(), r.ampVelcurve.end());
        std::sort (points.begin(), points.end());
        if (points.back().first < 127)
            points.emplace_back (127, 1.0);
        curve = points.back().second;
        for (size_t i = 1; i < points.size(); ++i)
            if (velocity <= points[i].first)
            {
                const auto [v0, g0] = points[i - 1];
                const auto [v1, g1] = points[i];
                curve = v1 == v0 ? g1 : g0 + (g1 - g0) * double (velocity - v0) / double (v1 - v0);
                break;
            }
    }
    else
        curve = double (velocity) * velocity / (127.0 * 127.0);
    const double track = std::clamp (r.ampVeltrack, -100.0, 100.0) / 100.0;
    return track >= 0 ? 1 - track + track * curve : 1 + track * curve; // negative: the harder, the softer
}

Player::Voice& Player::freeVoice()
{
    Voice* oldestReleased = nullptr;
    Voice* oldest = &voices_[0];
    for (auto& v : voices_)
    {
        if (v.stage == Stage::Done)
            return v;
        if (v.released && (oldestReleased == nullptr || v.started < oldestReleased->started))
            oldestReleased = &v;
        if (v.started < oldest->started)
            oldest = &v;
    }
    return oldestReleased != nullptr ? *oldestReleased : *oldest;
}

void Player::start (const Loaded& l, int key, int velocity, double gain)
{
    const Region& r = l.r;
    if (r.group != 0) // what this one shuts off: other keys only; a key struck again rings on under itself, as on the arranger keyboard
        for (auto& v : voices_)
            if (v.stage != Stage::Done && v.region != nullptr && v.region->r.offBy == r.group && !v.released && v.key != key)
                shutOff (v);

    Voice& v = freeVoice();
    v = Voice {};
    v.region = &l;
    v.key = key;
    v.velocity = velocity;
    v.keyDown = true;
    v.started = clock_;
    v.position = std::clamp (double (r.offset) * l.scale, 0.0, double (l.end));
    const double semitones = (key - r.keycenter) * r.keytrack / 100.0 + r.transpose + r.tune / 100.0 + keyPitch_[size_t (key)];
    v.ratio = std::pow (2.0, semitones / 12.0) * l.sample->rate / rate_;

    const double level = fromDb (r.volume) * r.amplitude / 100.0 * velocityGain (r, velocity) * keyGain_[size_t (key)] * gain;
    double keyPan = keyPan_[size_t (key)];
    if (keyPan > 1)
        keyPan = 2.0 * unit (random_) - 1.0;
    const double pan = keyPan >= -1 && l.sample->channels == 1 ? keyPan : std::clamp (r.pan, -100.0, 100.0) / 100.0;
    if (l.sample->channels == 1)
    {
        const double angle = (pan + 1) * kPi / 4; // equal power, 0 dB in each side at the centre
        v.gainL = float (level * std::cos (angle) * std::sqrt (2.0));
        v.gainR = float (level * std::sin (angle) * std::sqrt (2.0));
    }
    else
    {
        v.gainL = float (level * (pan > 0 ? 1 - pan : 1));
        v.gainR = float (level * (pan < 0 ? 1 + pan : 1));
        if (keyPan >= -1) // moved by balance from where it sits to where the key is wanted, each side at most doubled
        {
            const double to = (keyPan + 1) * kPi / 4;
            v.gainL *= float (std::min (2.0, std::cos (to) / std::max (0.05, std::cos (l.angle))));
            v.gainR *= float (std::min (2.0, std::sin (to) / std::max (0.05, std::sin (l.angle))));
        }
    }
    if (r.cutoff > 0)
        v.cutoff = r.cutoff * std::pow (2.0, ((key - r.filKeycenter) * r.filKeytrack + velocity / 127.0 * r.filVeltrack) / 1200.0);
    enter (v, Stage::Delay);
}

void Player::enter (Voice& v, Stage stage)
{
    const Region& r = v.region->r;
    const double vel = v.velocity / 127.0;
    v.stage = stage;
    switch (stage)
    {
        case Stage::Delay:
            v.stageLeft = r.ampDelay * rate_;
            if (v.stageLeft < 1)
                enter (v, Stage::Attack);
            return;
        case Stage::Attack:
        {
            const double samples = std::max (0.0, r.ampAttack + r.ampVel2Attack * vel) * rate_;
            if (samples < 1)
            {
                v.env = 1;
                enter (v, Stage::Hold);
                return;
            }
            v.env = 0;
            v.envStep = 1 / samples;
            v.stageLeft = samples;
            return;
        }
        case Stage::Hold:
            v.env = 1;
            v.stageLeft = r.ampHold * rate_;
            if (v.stageLeft < 1)
                enter (v, Stage::Decay);
            return;
        case Stage::Decay:
        {
            v.sustain = std::clamp ((r.ampSustain + r.ampVel2Sustain * vel) / 100.0, 0.0, 1.0);
            const double samples = std::max (0.0, r.ampDecay + r.ampVel2Decay * vel) * rate_;
            if (samples < 1)
            {
                v.env = v.sustain;
                enter (v, Stage::Sustain);
                return;
            }
            v.envMul = std::pow (0.001, 1 / samples); // 60 dB toward the sustain in the decay's time
            v.stageLeft = samples;
            return;
        }
        case Stage::Sustain:
            if (v.sustain < kSilent)
                v.stage = Stage::Done;
            return;
        case Stage::Release:
        {
            const double seconds = std::max (kShortestRelease, r.ampRelease + r.ampVel2Release * vel);
            v.envMul = std::pow (0.001, 1 / (seconds * rate_)); // 60 dB down in the release's time
            return;
        }
        case Stage::Done: return;
    }
}

void Player::holdBend (Voice& v)
{
    if (!v.bendHeld)
        v.bend = bend_, v.bendHeld = true;
}

void Player::release (Voice& v)
{
    if (v.stage == Stage::Done || v.stage == Stage::Release)
        return;
    v.released = true;
    holdBend (v);
    if (v.stage == Stage::Delay)
    {
        v.stage = Stage::Done;
        return;
    }
    enter (v, Stage::Release);
}

void Player::shutOff (Voice& v)
{
    // the voice shut off says how: its own release, or its off_time
    if (v.region->r.offMode == OffMode::Normal)
        release (v);
    else
    {
        v.released = true;
        holdBend (v);
        v.stage = Stage::Release;
        v.envMul = std::pow (0.001, 1.0 / std::max (1.0, v.region->r.offTime * rate_));
    }
}

void Player::takeOver (int key)
{
    for (auto& v : voices_)
        if (v.stage != Stage::Done && v.region != nullptr && v.key == key && !v.released)
            shutOff (v);
    takenOver_[size_t (key)] = true;
}

void Player::noteOn (int key, int velocity)
{
    key &= 127;
    if (velocity <= 0)
    {
        noteOff (key);
        return;
    }
    if (key < keyLow_ || key > keyHigh_)
    {
        return;
    }
    velocity = std::min (velocity, 127);
    bool first = true;
    int previous = -1; // the key pressed last that is still down: a transition is recorded for the interval from it
    for (int k = 0; k < 128; ++k)
        if (keyDown_[size_t (k)])
        {
            first = false;
            if (previous < 0 || keyOrder_[size_t (k)] > keyOrder_[size_t (previous)])
                previous = k;
        }
    // keys struck together are a chord, not a transition (the arranger keyboard, 2026-12-27: a tenor sax is a chord up to
    // 60 ms apart and a transition from 70; a trumpet and a violin up to 50 and from 60)
    if (previous >= 0 && clock_ - keyTime_[size_t (previous)] < uint64_t (0.06 * rate_)
        && std::any_of (regions_.begin(), regions_.end(), [] (const Loaded& l) { return l.r.byInterval; }))
        first = true;
    keyDown_[size_t (key)] = true;
    keyOrder_[size_t (key)] = ++order_;
    takenOver_[size_t (key)] = false;
    keyTime_[size_t (key)] = clock_;
    keyVelocity_[size_t (key)] = velocity;
    for (const auto& l : regions_)
        if (l.r.swLokey >= 0 && key >= l.r.swLokey && key <= l.r.swHikey)
        {
            lastSwitch_ = key;
            break;
        }

    // a note retriggered while the pedal holds it: the old one rings on, as on a piano, until the pedal goes up
    const double chance = unit (random_);
    auto eligible = [&] (const Loaded& l) {
        const Region& r = l.r;
        if (key < r.lokey || key > r.hikey || velocity < r.lovel || velocity > r.hivel)
            return false;
        if (r.trigger == Trigger::Release || (r.trigger == Trigger::First && !first) || (r.trigger == Trigger::Legato && first))
            return false;
        if (r.byInterval && (first || key - previous < r.loInterval || key - previous > r.hiInterval))
            return false;
        if (r.swLast >= 0 && lastSwitch_ != r.swLast)
            return false;
        if (r.swDown >= 0 && !keyDown_[size_t (r.swDown)])
            return false;
        if (r.swUp >= 0 && keyDown_[size_t (r.swUp)])
            return false;
        return cc64_ >= r.locc64 && cc64_ <= r.hicc64;
    };
    // x_seq_random: one position for the note, by chance, not the last one again
    int randomLength = 0;
    for (const auto& l : regions_)
        if (l.r.seqRandom && l.r.seqLength > 1 && eligible (l))
            randomLength = std::max (randomLength, l.r.seqLength);
    int randomPosition = 0;
    if (randomLength > 1)
    {
        // the first stroke of a key takes the first recording, as the reference player does: a render starts the same every time
        const int last = lastRandomPosition_[size_t (key)];
        randomPosition = last > 0 ? 1 + std::min (randomLength - 2, int (unit (random_) * (randomLength - 1))) : 1;
        if (last > 0 && randomPosition >= last)
            ++randomPosition;
        lastRandomPosition_[size_t (key)] = randomPosition;
    }
    bool taken = false;
    for (auto& l : regions_)
    {
        if (!eligible (l))
            continue;
        const Region& r = l.r;
        bool play;
        if (r.seqRandom && r.seqLength > 1)
            play = r.seqPosition == randomPosition;
        else
        {
            ++l.sequence;
            play = ((l.sequence - 1) % r.seqLength) + 1 == r.seqPosition;
        }
        if (play && chance >= r.lorand && (chance < r.hirand || r.hirand >= 1))
        {
            // a transition holds the end of the note it comes from: that note's own sound ends here, and its key plays no release
            // sample when it goes up (measured on the arranger keyboard, 2026-12-26: it ends the first note itself)
            if (r.byInterval && !taken)
            {
                takeOver (previous);
                takenOver_[size_t (key)] = false; // the same key again: it is the new note's key too
                taken = true;
            }
            start (l, key, velocity, 1.0);
        }
    }
}

void Player::releaseKey (int key)
{
    for (auto& v : voices_)
        if (v.stage != Stage::Done && v.key == key && !v.released && v.region->r.trigger != Trigger::Release
            && v.region->mode != LoopMode::OneShot)
            release (v);
    // a one-shot plays on, but its key is up: it keeps its bend as well
    for (auto& v : voices_)
        if (v.stage != Stage::Done && v.key == key && v.region != nullptr && v.region->mode == LoopMode::OneShot)
            holdBend (v);
    if (takenOver_[size_t (key)]) // its end was in the transition that took over
    {
        takenOver_[size_t (key)] = false;
        return;
    }
    // its release samples, at the velocity it was struck with, softer the longer it was held
    const double held = double (clock_ - keyTime_[size_t (key)]) / rate_;
    const int velocity = std::max (1, keyVelocity_[size_t (key)]);
    for (const auto& l : regions_)
    {
        const Region& r = l.r;
        if (r.trigger != Trigger::Release || key < r.lokey || key > r.hikey || velocity < r.lovel || velocity > r.hivel)
            continue;
        if ((r.swLast >= 0 && lastSwitch_ != r.swLast) || cc64_ < r.locc64 || cc64_ > r.hicc64)
            continue;
        const double gain = fromDb (-r.rtDecay * held);
        if (gain > kSilent)
        {
            start (l, key, velocity, gain);
            // a release sample is never held by its key: it plays its envelope out
            for (auto& v : voices_)
                if (v.region == &l && v.started == clock_)
                {
                    v.keyDown = false;
                    holdBend (v);
                }
        }
    }
}

void Player::noteOff (int key)
{
    key &= 127;
    if (!keyDown_[size_t (key)])
        return;
    keyDown_[size_t (key)] = false;
    if (cc64_ >= 64)
    {
        for (auto& v : voices_)
            if (v.stage != Stage::Done && v.key == key && !v.released)
                v.pedalHeld = true;
        pedalKeys_[size_t (key)] = true;
        return;
    }
    releaseKey (key);
}

void Player::controller (int number, int value)
{
    value = std::clamp (value, 0, 127);
    switch (number)
    {
        case 7: volume_ = value * value / (127.0 * 127.0); break;
        case 11: expression_ = value * value / (127.0 * 127.0); break;
        case 10: pan_ = std::clamp ((value - 64) / 63.0, -1.0, 1.0); break;
        case 64:
        {
            const bool wasDown = cc64_ >= 64;
            cc64_ = value;
            if (wasDown && value < 64)
                for (int k = 0; k < 128; ++k)
                    if (pedalKeys_[size_t (k)])
                    {
                        pedalKeys_[size_t (k)] = false;
                        if (!keyDown_[size_t (k)])
                            releaseKey (k);
                    }
            break;
        }
        case 120: allSoundOff(); break;
        case 121: resetControllers(); break;
        case 123: allNotesOff(); break;
        default: break;
    }
}

void Player::pitchBend (int value)
{
    bend_ = std::clamp ((value - 8192) / (value >= 8192 ? 8191.0 : 8192.0), -1.0, 1.0);
}

void Player::allNotesOff()
{
    cc64_ = 0;
    pedalKeys_.fill (false);
    for (int k = 0; k < 128; ++k)
        if (keyDown_[size_t (k)])
        {
            keyDown_[size_t (k)] = false;
            releaseKey (k);
        }
    for (auto& v : voices_)
        if (v.stage != Stage::Done && !v.released && v.region->mode != LoopMode::OneShot)
            release (v);
}

void Player::allSoundOff()
{
    for (auto& v : voices_)
        v.stage = Stage::Done, v.region = nullptr;
    keyDown_.fill (false);
    pedalKeys_.fill (false);
    takenOver_.fill (false);
    lastRandomPosition_.fill (0);
    for (auto& l : regions_)
        l.sequence = 0;
    lastSwitch_ = defaultSwitch_;
    width_.clear();
}

void Player::resetControllers()
{
    volume_ = 100.0 * 100.0 / (127.0 * 127.0); // GM: volume 100, expression 127, pan centre
    expression_ = 1;
    pan_ = 0;
    bend_ = 0;
    if (cc64_ >= 64)
        controller (64, 0);
    cc64_ = 0;
}

int Player::voicesSounding() const
{
    int n = 0;
    for (const auto& v : voices_)
        n += v.stage != Stage::Done;
    return n;
}

float Player::read (const Voice& v, int c, int64_t i) const
{
    const Loaded& l = *v.region;
    const bool looping = l.mode == LoopMode::Continuous || (l.mode == LoopMode::Sustain && !v.released);
    if (i < 0)
        return 0;
    if (looping && i > l.loopEnd)
        i = l.loopStart + (i - l.loopStart) % (l.loopEnd - l.loopStart + 1);
    if (i > l.end)
        return i <= l.end + Sample::kPad && l.end + Sample::kPad < int64_t (l.sample->data[0].size()) ? 0.0f : 0.0f;
    return l.sample->at (c, i);
}

void Player::renderVoice (Voice& v, float* outL, float* outR, int n)
{
    const Loaded& l = *v.region;
    const Region& r = l.r;
    const Sample& s = *l.sample;
    const double bend = v.bendHeld ? v.bend : bend_;
    const double bendCents = bend >= 0 ? bend * r.bendUp : -bend * r.bendDown;
    double vibrato = 0;
    if (r.pitchLfoFreq > 0 && r.pitchLfoDepth != 0 && v.lfoAge >= r.pitchLfoDelay)
        vibrato = r.pitchLfoDepth * std::sin (2 * kPi * v.lfoPhase);
    double tremolo = 1;
    if (r.ampLfoFreq > 0 && r.ampLfoDepth != 0 && v.lfoAge >= r.ampLfoDelay)
        tremolo = fromDb (r.ampLfoDepth * std::sin (2 * kPi * v.lfoPhase * r.ampLfoFreq / std::max (1e-9, r.pitchLfoFreq > 0 ? r.pitchLfoFreq : r.ampLfoFreq)));
    const double lfoFreq = r.pitchLfoFreq > 0 ? r.pitchLfoFreq : r.ampLfoFreq;
    v.lfoAge += n / rate_;
    v.lfoPhase = std::fmod (v.lfoPhase + n * lfoFreq / rate_, 1.0);
    const double step = v.ratio * std::pow (2.0, (bendCents + vibrato) / 1200.0);

    // the filter: a state-variable filter, its coefficients for the chunk
    const bool filtering = v.cutoff > 0;
    double g = 0, k = 1.4142;
    if (filtering)
    {
        g = std::tan (kPi * std::clamp (v.cutoff, 10.0, 0.45 * rate_) / rate_);
        k = 1 / (0.7071 * fromDb (std::max (0.0, r.resonance)));
    }
    const bool looping = l.mode == LoopMode::Continuous || (l.mode == LoopMode::Sustain && !v.released);
    const double loopLength = double (l.loopEnd - l.loopStart + 1);
    const float gainL = float (v.gainL * tremolo), gainR = float (v.gainR * tremolo);
    const bool stereo = s.channels > 1;
    const float width = float (std::clamp (r.width, -100.0, 100.0) / 100.0);
    // the plain case, read straight from the sample: no loop, and the four points of the interpolation inside it
    const int16_t* data[2] { s.data[0].data(), s.data[stereo ? 1 : 0].data() }; // times s.scale
    const float scale = s.scale;
    const int64_t lastPlain = looping ? -1 : std::min (l.end, int64_t (s.data[0].size()) - 1) - 2;
    const bool whole = step == 1.0 && v.position == std::floor (v.position); // at the output's rate, on a frame: a copy

    for (int i = 0; i < n; ++i)
    {
        // most of a drum's life: a copy of the sample, held or dying away, no filter; done here as a run, the same sums as below
        if (whole && !filtering && (v.stage == Stage::Sustain || v.stage == Stage::Release) && v.position >= 1)
        {
            const auto at = int64_t (v.position);
            const int run = int (std::min<int64_t> (n - i, lastPlain - at + 1));
            if (run > 0)
            {
                const int16_t *a = data[0] + at, *b = data[1] + at;
                const float runL = gainL * scale, runR = gainR * scale;
                const bool dying = v.stage == Stage::Release;
                double env = v.env;
                for (int j = 0; j < run; ++j)
                {
                    if (dying)
                    {
                        env *= v.envMul;
                        if (env < kSilent)
                        {
                            v.env = env;
                            v.stage = Stage::Done;
                            return;
                        }
                    }
                    const float e = float (env);
                    if (stereo)
                    {
                        const float mid = 0.5f * float (a[j] + b[j]), side = 0.5f * float (a[j] - b[j]) * width;
                        outL[i + j] += (mid + side) * runL * e;
                        outR[i + j] += (mid - side) * runR * e;
                    }
                    else
                    {
                        outL[i + j] += float (a[j]) * runL * e;
                        outR[i + j] += float (a[j]) * runR * e;
                    }
                }
                v.env = env;
                v.position += double (run);
                i += run - 1;
                if (v.position > double (l.end))
                {
                    v.stage = Stage::Done;
                    return;
                }
                continue;
            }
        }

        // the envelope
        switch (v.stage)
        {
            case Stage::Delay:
                if (--v.stageLeft < 1)
                    enter (v, Stage::Attack);
                continue;
            case Stage::Attack:
                v.env += v.envStep;
                if (--v.stageLeft < 1)
                    enter (v, Stage::Hold);
                break;
            case Stage::Hold:
                if (--v.stageLeft < 1)
                    enter (v, Stage::Decay);
                break;
            case Stage::Decay:
                v.env = v.sustain + (v.env - v.sustain) * v.envMul;
                if (--v.stageLeft < 1)
                {
                    v.env = v.sustain;
                    enter (v, Stage::Sustain);
                }
                break;
            case Stage::Sustain: break;
            case Stage::Release:
                v.env *= v.envMul;
                if (v.env < kSilent)
                    v.stage = Stage::Done;
                break;
            case Stage::Done: break;
        }
        if (v.stage == Stage::Done)
            return;

        const auto at = int64_t (v.position);
        const float t = float (v.position - double (at));
        float x[2];
        if (at >= 1 && at <= lastPlain)
        {
            if (whole)
                x[0] = float (data[0][at]) * scale, x[1] = float (data[1][at]) * scale;
            else
                for (int c = 0; c < (stereo ? 2 : 1); ++c)
                {
                    const int16_t* d = data[c] + at;
                    x[c] = hermite (float (d[-1]), float (d[0]), float (d[1]), float (d[2]), t) * scale;
                }
        }
        else
            for (int c = 0; c < (stereo ? 2 : 1); ++c)
                x[c] = hermite (read (v, c, at - 1), read (v, c, at), read (v, c, at + 1), read (v, c, at + 2), t);
        if (filtering)
            for (int c = 0; c < (stereo ? 2 : 1); ++c)
            {
                const double hp = (x[c] - (k + g) * v.s1[c] - v.s2[c]) / (1 + g * (g + k)), bp = g * hp + v.s1[c], lp = g * bp + v.s2[c];
                v.s1[c] = g * hp + bp;
                v.s2[c] = g * bp + lp;
                switch (r.filter)
                {
                    case Region::Filter::HighPass2:
                    case Region::Filter::HighPass1: x[c] = float (hp); break;
                    case Region::Filter::BandPass2: x[c] = float (bp * k); break;
                    default: x[c] = float (lp); break;
                }
            }
        const float e = float (v.env);
        if (stereo)
        {
            const float mid = 0.5f * (x[0] + x[1]), side = 0.5f * (x[0] - x[1]) * width;
            outL[i] += (mid + side) * gainL * e;
            outR[i] += (mid - side) * gainR * e;
        }
        else
        {
            outL[i] += x[0] * gainL * e;
            outR[i] += x[0] * gainR * e;
        }

        v.position += step;
        if (looping)
        {
            if (v.position > double (l.loopEnd) + 1)
                v.position -= loopLength * std::floor ((v.position - double (l.loopEnd) - 1) / loopLength + 1);
        }
        else if (v.position > double (l.end))
        {
            v.stage = Stage::Done;
            return;
        }
    }
}

void Player::render (float* l, float* r, int n)
{
    for (int done = 0; done < n;)
    {
        const int m = std::min ({ n - done, kChunk, int (scratch_[0].size()) });
        std::fill (scratch_[0].begin(), scratch_[0].begin() + m, 0.0f);
        std::fill (scratch_[1].begin(), scratch_[1].begin() + m, 0.0f);
        for (auto& v : voices_)
            if (v.stage != Stage::Done)
            {
                renderVoice (v, scratch_[0].data(), scratch_[1].data(), m);
                if (v.stage == Stage::Done)
                    v.region = nullptr;
            }
        width_.process (scratch_[0].data(), scratch_[1].data(), m);
        // the channel's volume and pan, ramped over the chunk so a change does not click
        const double target = volume_ * expression_;
        const double gainStep = (target - volumeNow_) / m, panStep = (pan_ - panNow_) / m;
        for (int i = 0; i < m; ++i)
        {
            volumeNow_ += gainStep;
            panNow_ += panStep;
            const double gl = volumeNow_ * (panNow_ > 0 ? 1 - panNow_ : 1), gr = volumeNow_ * (panNow_ < 0 ? 1 + panNow_ : 1);
            l[done + i] += float (scratch_[0][size_t (i)] * gl);
            r[done + i] += float (scratch_[1][size_t (i)] * gr);
        }
        volumeNow_ = target;
        panNow_ = pan_;
        clock_ += uint64_t (m);
        done += m;
    }
}
} // namespace ts
