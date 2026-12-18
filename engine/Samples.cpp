// SPDX-License-Identifier: MIT
#include "Samples.h"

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
    auto sample = path.size() && path[0] == '*' ? made (path) : reader_->read (path, error);
    if (sample == nullptr)
    {
        if (error.empty())
            error = "cannot read " + path;
        return {};
    }
    std::scoped_lock l (lock_);
    return samples_.emplace (path, sample).first->second;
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
