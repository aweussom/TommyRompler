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
    JuceReader() { formats_.registerBasicFormats(); }

    std::shared_ptr<const Sample> read (const std::string& path, std::string& error) override
    {
        const juce::File file (juce::String::fromUTF8 (path.c_str()));
        std::unique_ptr<juce::AudioFormatReader> reader (formats_.createReaderFor (file));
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
        for (int c = 0; c < s->channels; ++c)
        {
            s->data[c].assign (size_t (s->frames + Sample::kPad), 0.0f);
            std::copy (buffer.getReadPointer (c), buffer.getReadPointer (c) + s->frames, s->data[c].begin());
        }
        // a loop in the file (WAV "smpl"): JUCE gives it as metadata
        const auto& meta = reader->metadataValues;
        if (meta.getValue ("NumSampleLoops", "0").getIntValue() > 0)
        {
            s->loopStart = meta.getValue ("Loop0Start", "-1").getLargeIntValue();
            s->loopEnd = meta.getValue ("Loop0End", "-1").getLargeIntValue();
        }
        return s;
    }

private:
    juce::AudioFormatManager formats_;
};
} // namespace

std::unique_ptr<SampleReader> makeFileReader() { return std::make_unique<JuceReader>(); }
} // namespace ts
