// SPDX-License-Identifier: MIT
#include "Multi.h"

#include <algorithm>
#include <cmath>

namespace ts
{
Multi::Multi (const Library& library, SamplePool& pool)
{
    for (int c = 0; c < kParts; ++c)
        parts_.push_back (std::make_unique<Channel> (library, pool));
}

void Multi::prepare (double rate, int maxBlock)
{
    block_ = std::max (1, maxBlock);
    for (auto& s : scratch_)
        s.assign (size_t (block_), 0.0f);
    for (int c = 0; c < kParts; ++c)
    {
        parts_[size_t (c)]->prepare (rate, block_);
        parts_[size_t (c)]->setChannel (c + 1);
    }
}

void Multi::midi (const uint8_t* d, size_t size)
{
    if (size == 0)
        return;
    if (d[0] == 0xF0)
    {
        for (auto& p : parts_)
            p->midi (d, size);
        return;
    }
    if (d[0] >= 0x80 && d[0] < 0xF0)
        parts_[size_t (d[0] & 0x0F)]->midi (d, size);
}

void Multi::render (float* mixL, float* mixR, float* const* outs, int n)
{
    bool anySolo = false;
    for (const auto& m : mix_)
        anySolo = anySolo || m.solo.load();
    for (int c = 0; c < kParts; ++c)
    {
        auto& l = scratch_[0];
        auto& r = scratch_[1];
        std::fill (l.begin(), l.begin() + n, 0.0f);
        std::fill (r.begin(), r.begin() + n, 0.0f);
        parts_[size_t (c)]->render (l.data(), r.data(), n); // also when muted: its voices run on, as a mixer's channel does
        auto& m = mix_[size_t (c)];
        if (m.mute.load() || (anySolo && !m.solo.load()))
            continue;
        // pan as a balance: the far side down, the near side as it is, so the centre is the part as it was
        const float pan = std::clamp (m.pan.load(), -1.0f, 1.0f), gain = m.gain.load();
        const float gl = gain * std::min (1.0f, 1.0f - pan), gr = gain * std::min (1.0f, 1.0f + pan);
        float* toL = mixL;
        float* toR = mixR;
        if (outs != nullptr && outs[2 * c] != nullptr && outs[2 * c + 1] != nullptr)
            toL = outs[2 * c], toR = outs[2 * c + 1];
        float peak = 0;
        for (int i = 0; i < n; ++i)
        {
            const float a = gl * l[size_t (i)], b = gr * r[size_t (i)];
            toL[i] += a;
            toR[i] += b;
            peak = std::max (peak, std::max (std::abs (a), std::abs (b)));
        }
        auto& held = mix_[size_t (c)].peak;
        if (peak > held.load())
            held = peak;
    }
}

bool Multi::pending() const
{
    return std::any_of (parts_.begin(), parts_.end(), [] (const auto& p) { return p->pending(); });
}

std::string Multi::load()
{
    std::string problems;
    for (int c = 0; c < kParts; ++c)
        if (parts_[size_t (c)]->pending())
            if (const auto problem = parts_[size_t (c)]->load(); !problem.empty())
                problems += "channel " + std::to_string (c + 1) + ": " + problem + "\n";
    return problems;
}
} // namespace ts
