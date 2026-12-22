// SPDX-License-Identifier: MIT
#include "Samples.h"

#include "Sf2.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <random>

namespace ts
{
namespace
{
std::shared_ptr<const Sample> made (const std::string& name)
{
    auto s = std::make_shared<Sample>();
    s->rate = 48000;
    if (name == "*sine")
    {
        // one cycle of 440 Hz is not a whole number of frames at 48 kHz: 480 frames of 100 Hz, looped, and keycenter 60 plays it at its pitch
        std::vector<float> x (480 + Sample::kPad); // the pad goes on round the cycle
        for (size_t i = 0; i < x.size(); ++i)
            x[i] = float (std::sin (2 * 3.14159265358979 * double (i % 480) / 480.0));
        const float* c[1] { x.data() };
        s->store (c, 1, int64_t (x.size()));
        s->frames = 480;
        s->loopStart = 0;
        s->loopEnd = s->frames - 1;
    }
    else if (name == "*noise")
    {
        std::minstd_rand random (1);
        std::vector<float> x (48000);
        for (auto& v : x)
            v = float (random()) / float (std::minstd_rand::max()) * 2 - 1;
        const float* c[1] { x.data() };
        s->store (c, 1, int64_t (x.size()));
        s->loopStart = 0;
        s->loopEnd = s->frames - 1;
    }
    else if (name == "*silence")
    {
        s->frames = 1;
        s->data[0].assign (size_t (1 + Sample::kPad), 0);
    }
    else
        return {};
    return s;
}
} // namespace

void Sample::store (const float* const* x, int count, int64_t n, size_t stride)
{
    channels = count > 1 ? 2 : 1;
    frames = n;
    float peak = 0;
    bool sixteen = true; // every value n / 32768: a 16-bit file, kept exactly
    for (int c = 0; c < channels; ++c)
        for (int64_t i = 0; i < n; ++i)
        {
            const float v = x[c][size_t (i) * stride];
            peak = std::max (peak, std::abs (v));
            sixteen = sixteen && v * 32768.0f == std::nearbyint (v * 32768.0f);
        }
    // else (a lossy file, a resampled one, 24 bit) the sample's own peak is full scale: a quiet one keeps its 16 bits of detail
    scale = sixteen && peak <= 1.0f ? 1.0f / 32768.0f : std::max (peak, 1e-9f) / 32767.0f;
    const float inverse = 1.0f / scale;
    for (int c = 0; c < channels; ++c)
    {
        data[c].assign (size_t (n + kPad), 0);
        for (int64_t i = 0; i < n; ++i)
            data[c][size_t (i)] = int16_t (std::clamp (std::lround (x[c][size_t (i) * stride] * inverse), -32768L, 32767L));
    }
    if (channels == 1)
        data[1].clear(); // a mono sample keeps no second channel
}

namespace
{
/** A file's size and last write, to see it changed; zeros when it cannot be looked at (made sounds, SoundFont parts). */
std::pair<uintmax_t, int64_t> stamp (const std::string& path)
{
    std::error_code e;
    const std::filesystem::path file (std::u8string (path.begin(), path.end())); // UTF-8, as the paths are
    const auto size = std::filesystem::file_size (file, e);
    if (e)
        return {};
    const auto time = std::filesystem::last_write_time (file, e);
    return { size, e ? 0 : int64_t (time.time_since_epoch().count()) };
}
} // namespace

std::shared_ptr<const Sample> SamplePool::get (const std::string& path, std::string& error)
{
    const auto now = stamp (path);
    {
        std::scoped_lock l (lock_);
        if (const auto found = samples_.find (path); found != samples_.end())
        {
            if (stamps_[path] == now)
            {
                used_[path] = ++asks_;
                return found->second;
            }
            // changed on disk since (a set cut again): what was made from it goes too; players that hold it keep it until they let go
            for (auto i = samples_.begin(); i != samples_.end();)
                i = i->first == path || i->first.rfind (path + "@", 0) == 0 ? samples_.erase (i) : std::next (i);
        }
    }
    auto sample = path.size() && path[0] == '*' ? made (path) : isSf2 (path) ? readSf2Sample (path, error) : reader_->read (path, error);
    if (sample == nullptr)
    {
        if (error.empty())
            error = "cannot read " + path;
        return {};
    }
    std::scoped_lock l (lock_);
    stamps_[path] = now;
    used_[path] = ++asks_;
    return samples_.emplace (path, sample).first->second;
}

namespace
{
double besselI0 (double x)
{
    double sum = 1, term = 1;
    for (int k = 1; k < 40; ++k)
    {
        term *= (x / (2 * k)) * (x / (2 * k));
        sum += term;
    }
    return sum;
}

/** Resampled by a Kaiser-windowed sinc, 32 taps a side at the lower of the two rates, cut off a little under its Nyquist. */
std::shared_ptr<Sample> resample (const Sample& in, double rate)
{
    constexpr int kHalf = 32;
    constexpr double kBeta = 9.0, kPi = 3.14159265358979323846;
    const double step = in.rate / rate;                  // source frames an output frame
    const double fc = 0.97 * std::min (1.0, 1.0 / step); // of the source's Nyquist
    const double reach = kHalf / fc;                     // source frames a side
    // the kernel against x (source frames times fc), tabulated: kSteps a unit, linear between
    constexpr int kSteps = 1024;
    static const std::vector<float> table = [] {
        std::vector<float> k (size_t (kHalf * kSteps + 2));
        const double norm = 1.0 / besselI0 (kBeta);
        for (size_t j = 0; j < k.size(); ++j)
        {
            const double x = double (j) / kSteps, w = x / kHalf;
            k[j] = w >= 1 ? 0.0f : float ((x == 0 ? 1.0 : std::sin (kPi * x) / (kPi * x)) * besselI0 (kBeta * std::sqrt (1 - w * w)) * norm);
        }
        return k;
    }();
    auto out = std::make_shared<Sample>();
    out->channels = in.channels;
    out->rate = rate;
    out->frames = int64_t (std::floor ((in.frames - 1) / step)) + 1;
    std::vector<float> made[2];
    for (int c = 0; c < in.channels; ++c)
    {
        auto& data = made[c];
        data.assign (size_t (out->frames), 0.0f);
        for (int64_t n = 0; n < out->frames; ++n)
        {
            const double t = double (n) * step;
            const int64_t first = std::max<int64_t> (0, int64_t (std::ceil (t - reach))), last = std::min<int64_t> (in.frames - 1, int64_t (std::floor (t + reach)));
            double sum = 0;
            for (int64_t i = first; i <= last; ++i)
            {
                const double at = std::abs (double (i) - t) * fc * kSteps;
                const auto j = size_t (at);
                if (j + 1 >= table.size())
                    continue;
                const double f = at - double (j);
                sum += in.at (c, i) * (table[j] + f * (table[j + 1] - table[j]));
            }
            data[size_t (n)] = float (sum * fc);
        }
    }
    const float* x[2] { made[0].data(), made[1].data() };
    const double rateWas = out->rate;
    out->store (x, in.channels, out->frames);
    out->rate = rateWas;
    return out;
}
} // namespace

std::shared_ptr<const Sample> SamplePool::atRate (const std::string& path, const std::shared_ptr<const Sample>& sample, double rate)
{
    if (sample == nullptr || sample->rate == rate)
        return sample;
    const auto key = path + "@" + std::to_string (int64_t (rate));
    {
        std::scoped_lock l (lock_);
        if (const auto found = samples_.find (key); found != samples_.end())
        {
            used_[key] = ++asks_;
            return found->second;
        }
    }
    std::shared_ptr<const Sample> made = resample (*sample, rate);
    std::scoped_lock l (lock_);
    used_[key] = ++asks_;
    return samples_.emplace (key, made).first->second;
}

void SamplePool::trim (size_t keepBytes)
{
    std::scoped_lock l (lock_);
    auto size = [] (const Sample& s) { return (s.data[0].size() + s.data[1].size()) * sizeof (int16_t); };
    size_t total = 0;
    std::vector<std::pair<uint64_t, std::string>> unused; // when last asked for, and its name
    for (const auto& [path, s] : samples_)
    {
        total += size (*s);
        if (s.use_count() == 1) // only the pool holds it
            unused.emplace_back (used_[path], path);
    }
    std::sort (unused.begin(), unused.end());
    for (const auto& [asked, path] : unused)
    {
        if (total <= keepBytes)
            break;
        total -= size (*samples_[path]);
        samples_.erase (path);
        used_.erase (path);
    }
    for (auto i = stamps_.begin(); i != stamps_.end();)
        i = samples_.count (i->first) == 0 ? stamps_.erase (i) : std::next (i);
}

size_t SamplePool::bytes() const
{
    std::scoped_lock l (lock_);
    size_t n = 0;
    for (const auto& [path, s] : samples_)
        n += (s->data[0].size() + s->data[1].size()) * sizeof (int16_t);
    return n;
}
} // namespace ts
