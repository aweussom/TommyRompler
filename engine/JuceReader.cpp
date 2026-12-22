// SPDX-License-Identifier: MIT
// JuceReader.cpp - the engine's one use of JUCE: reading sound files. Another reader can take its place (Samples.h).
#include "Samples.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace ts
{
namespace
{
class JuceReader final : public SampleReader
{
public:
    std::shared_ptr<const Sample> read (const std::string& path, std::string& error) override
    {
        // one set of formats a thread: a voice's files are read on several at once (Player::load)
        thread_local const auto formats = [] {
            auto f = std::make_unique<juce::AudioFormatManager>();
            f->registerBasicFormats();
            return f;
        }();
        const juce::File file (juce::String::fromUTF8 (path.c_str()));
        std::unique_ptr<juce::AudioFormatReader> reader (formats->createReaderFor (file));
        if (reader == nullptr)
        {
            error = file.existsAsFile() ? "not a sound file: " + path : "no such file: " + path;
            return {};
        }
        auto s = std::make_shared<Sample>();
        s->channels = juce::jlimit (1, 2, int (reader->numChannels));
        s->rate = reader->sampleRate;
        s->frames = reader->lengthInSamples;
        juce::AudioBuffer<float> buffer (s->channels, int (s->frames));
        reader->read (&buffer, 0, int (s->frames), 0, true, s->channels > 1);
        const float* x[2] { buffer.getReadPointer (0), buffer.getReadPointer (s->channels - 1) };
        s->store (x, s->channels, s->frames);
        // a loop in the file (WAV "smpl"): JUCE gives it as metadata
        const auto& meta = reader->metadataValues;
        if (meta.getValue ("NumSampleLoops", "0").getIntValue() > 0)
        {
            s->loopStart = meta.getValue ("Loop0Start", "-1").getLargeIntValue();
            s->loopEnd = meta.getValue ("Loop0End", "-1").getLargeIntValue();
        }
        return s;
    }

};
} // namespace

std::unique_ptr<SampleReader> makeFileReader() { return std::make_unique<JuceReader>(); }
} // namespace ts
