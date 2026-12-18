// SPDX-License-Identifier: MIT
#include "Samples.h"

#include "Sf2.h"

#include <cmath>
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
        s->frames = 480;
        s->data[0].resize (size_t (s->frames + Sample::kPad));
        for (int64_t i = 0; i < s->frames + Sample::kPad; ++i)
            s->data[0][size_t (i)] = float (std::sin (2 * 3.14159265358979 * double (i % s->frames) / double (s->frames)));
        s->loopStart = 0;
        s->loopEnd = s->frames - 1;
    }
    else if (name == "*noise")
    {
        std::minstd_rand random (1);
        s->frames = 48000;
        s->data[0].resize (size_t (s->frames + Sample::kPad));
        for (int64_t i = 0; i < s->frames; ++i)
            s->data[0][size_t (i)] = float (random()) / float (std::minstd_rand::max()) * 2 - 1;
        s->loopStart = 0;
        s->loopEnd = s->frames - 1;
    }
    else if (name == "*silence")
    {
        s->frames = 1;
        s->data[0].assign (size_t (1 + Sample::kPad), 0.0f);
    }
    else
        return {};
    return s;
}
} // namespace

std::shared_ptr<const Sample> SamplePool::get (const std::string& path, std::string& error)
{
    {
        std::scoped_lock l (lock_);
        if (const auto found = samples_.find (path); found != samples_.end())
            return found->second;
    }
    auto sample = path.size() && path[0] == '*' ? made (path) : isSf2 (path) ? readSf2Sample (path, error) : reader_->read (path, error);
    if (sample == nullptr)
    {
        if (error.empty())
            error = "cannot read " + path;
        return {};
    }
    std::scoped_lock l (lock_);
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
    for (int c = 0; c < in.channels; ++c)
    {
        auto& data = out->data[c];
        data.assign (size_t (out->frames + Sample::kPad), 0.0f);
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
            return found->second;
    }
    std::shared_ptr<const Sample> made = resample (*sample, rate);
    std::scoped_lock l (lock_);
    return samples_.emplace (key, made).first->second;
}

void SamplePool::trim()
{
    std::scoped_lock l (lock_);
    for (auto i = samples_.begin(); i != samples_.end();)
        i = i->second.use_count() == 1 ? samples_.erase (i) : std::next (i);
}

size_t SamplePool::bytes() const
{
    std::scoped_lock l (lock_);
    size_t n = 0;
    for (const auto& [path, s] : samples_)
        n += (s->data[0].size() + s->data[1].size()) * sizeof (float);
    return n;
}
} // namespace ts
