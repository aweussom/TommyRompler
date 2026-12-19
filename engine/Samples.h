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
    std::vector<float> data[2]; // one or two channels, with kPad frames of silence after the end, for the interpolation
    int channels = 1;
    double rate = 44100;
    int64_t frames = 0;
    int64_t loopStart = -1, loopEnd = -1; // from the file; end is the last frame of the loop, as in SFZ
    static constexpr int kPad = 4;

    float at (int c, int64_t i) const { return data[channels > 1 ? c : 0][size_t (i)]; }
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
    void trim();
    size_t bytes() const;

private:
    std::unique_ptr<SampleReader> reader_;
    mutable std::mutex lock_;
    std::map<std::string, std::shared_ptr<const Sample>> samples_;
    std::map<std::string, std::pair<uintmax_t, int64_t>> stamps_; // a file's size and time when it was read: changed on disk, it is read again
};
} // namespace ts
