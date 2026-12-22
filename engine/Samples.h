// SPDX-License-Identifier: MIT
// Samples.h - sounds in memory, each read once however many regions use it. Reading a file is the one thing the engine asks of a
// framework (SampleReader), so the rest of it stands on the standard library alone.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace ts
{
struct Sample
{
    // One or two channels, with kPad frames of silence after the end, for the interpolation. 16 bit, half the memory of float (a
    // tablet's few GB, 2026-12-21): a value times scale is the sound. A 16-bit file comes back exactly; a louder one (a lossy file
    // decodes past 1.0) gets a larger scale, so nothing clips.
    std::vector<int16_t> data[2];
    float scale = 1.0f / 32768.0f;
    int channels = 1;
    double rate = 44100;
    int64_t frames = 0;
    int64_t loopStart = -1, loopEnd = -1; // from the file; end is the last frame of the loop, as in SFZ
    static constexpr int kPad = 4;

    float at (int c, int64_t i) const { return float (data[channels > 1 ? c : 0][size_t (i)]) * scale; }
    /** Keeps float frames: channel c's frame i is x[c][i * stride]. Sets channels and frames, and pads; rate and loop are left. */
    void store (const float* const* x, int count, int64_t n, size_t stride = 1);
};

class SampleReader
{
public:
    virtual ~SampleReader() = default;
    /** Reads a whole file into memory, or returns nothing. Not on the audio thread. */
    virtual std::shared_ptr<const Sample> read (const std::string& path, std::string& error) = 0;
};

/** WAV, FLAC, Ogg and AIFF, by JUCE (JuceReader.cpp). */
std::unique_ptr<SampleReader> makeFileReader();

/** Shared samples by path; "*sine", "*silence" and "*noise" are made, not read. */
class SamplePool
{
public:
    explicit SamplePool (std::unique_ptr<SampleReader> reader) : reader_ (std::move (reader)) {}
    std::shared_ptr<const Sample> get (const std::string& path, std::string& error);
    /** The sample at another rate, by a long windowed sinc, made once and kept like the others. Not on the audio thread. */
    std::shared_ptr<const Sample> atRate (const std::string& path, const std::shared_ptr<const Sample>& sample, double rate);
    /** Lets go of samples no region uses any more. */
    void trim() { trim (0); }
    /** Lets go of samples no region uses, the longest unused first, until the pool holds at most keepBytes: what was used lately stays
        for the next instrument that wants it. What is in use always stays, however much it is. */
    void trim (size_t keepBytes);
    size_t bytes() const;

private:
    std::unique_ptr<SampleReader> reader_;
    mutable std::mutex lock_;
    std::map<std::string, std::shared_ptr<const Sample>> samples_;
    std::map<std::string, std::pair<uintmax_t, int64_t>> stamps_; // a file's size and time when it was read: changed on disk, it is read again
    std::map<std::string, uint64_t> used_;                          // when each was last asked for, in asks: the oldest goes first
    uint64_t asks_ = 0;
};
} // namespace ts
