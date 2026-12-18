// SPDX-License-Identifier: MIT
// Multi.h - a whole GM/XG synth: sixteen Channels, one for each MIDI channel, as a sound module or a multi-timbral sampler has them.
// A channel message goes to its channel's part, a SysEx to all. Each part has a level, a pan, mute and solo, and either goes into the
// mix or out on its own.
//
// Threads as Channel's: midi() and render() on the audio thread, which allocates nothing; load() on another, or in between offline.
// A host gives a GM or XG System On first among the messages at its moment (Channel::isSystemOn).
#pragma once

#include "Channel.h"

#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace ts
{
class Multi
{
public:
    static constexpr int kParts = 16;

    Multi (const Library& library, SamplePool& pool);

    /** Allocates. Each part starts on its channel's default: channel 10 the standard kit, the others the first program. */
    void prepare (double rate, int maxBlock);
    void midi (const uint8_t* data, size_t size);
    /** n frames into the mix (added), and a part whose own output is given (non-null) into that instead. outs: 2 * kParts pointers, left
        and right of each part, or nullptr for none. n is at most the block given to prepare. */
    void render (float* mixL, float* mixR, float* const* outs, int n);

    bool pending() const;
    /** Reads what each part wants, once: a part whose last is not yet taken up by render() waits for the next call. Returns the problems,
        one line each, or "". Not on the audio thread. */
    std::string load();

    Channel& part (int index) { return *parts_[size_t (index)]; }
    const Channel& part (int index) const { return *parts_[size_t (index)]; }

    /** A part's mix, from any thread: gain (linear), pan -1..1, mute and solo (a solo anywhere mutes every part without one). */
    struct Mix
    {
        std::atomic<float> gain { 1.0f }, pan { 0.0f };
        std::atomic<bool> mute { false }, solo { false };
        std::atomic<float> peak { 0.0f }; // the loudest sample out since a reader last took it (exchange (0)), for a meter
    };
    Mix& mix (int index) { return mix_[size_t (index)]; }

private:
    std::vector<std::unique_ptr<Channel>> parts_;
    std::array<Mix, kParts> mix_;
    std::array<std::vector<float>, 2> scratch_;
    int block_ = 0;
};
} // namespace ts
