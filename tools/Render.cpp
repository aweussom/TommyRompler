// SPDX-License-Identifier: GPL-3.0-or-later
// rompler - TommyRompler on the command line, offline, no sound card:
//   rompler render <x.sfz> <in.mid> <out.wav> [--rate hz]        every channel through one SFZ instrument, at volume 127 (0 dB) until
//                                                                  the file sets it (the sampling tool's tests use it)
//   rompler play <in.mid> <out.wav> [options]                    a GM/XG synth: each channel its instrument by bank and program
//     --library <folder or map>   more instruments (after those of libraries.txt and TOMMYROMPLER_LIBRARIES; may come again)
//     --stems <folder>            also each channel by itself, ch01.wav ... ch16.wav
//     --drums <n>                 channel n is drums whatever its bank (again for more); --melodic <n> the other way
//     --rate <hz> (48000)  --tail <seconds> (3)
// Writes 32-bit float WAV: a hot kit peaks above 0 dBFS, and a fixed-point file would clip it. Tells which instrument each channel took, and what it could not find.
#include <cmath>
#include <Channel.h>
#include <Libraries.h>
#include <Sfz.h>

#include <juce_audio_formats/juce_audio_formats.h>

#include <iostream>
#include <map>

namespace
{
int fail (const juce::String& text)
{
    std::cerr << text << "\n";
    return 1;
}

bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& audio, double rate)
{
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (file);
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (32).withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    return writer != nullptr && writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
}

/** The file's events, all tracks in one, with their times in seconds. */
bool readMidi (const juce::File& file, juce::MidiMessageSequence& events)
{
    juce::FileInputStream in (file);
    juce::MidiFile midi;
    if (!in.openedOk() || !midi.readFrom (in))
        return false;
    midi.convertTimestampTicksToSeconds();
    for (int t = 0; t < midi.getNumTracks(); ++t)
        events.addSequence (*midi.getTrack (t), 0);
    events.sort();
    return true;
}
} // namespace

int main (int argc, char* argv[])
{
    // no message loop: only files are read and written
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::CharPointer_UTF8 (argv[i]));
    if (args.size() < 3)
        return fail ("rompler render <x.sfz> <in.mid> <out.wav>\nrompler play <in.mid> <out.wav> [--library p] [--stems folder] [--drums n] "
                     "[--melodic n] [--rate hz] [--tail s]");

    double rate = 48000, tail = 3;
    juce::StringArray libraries;
    juce::File stems;
    std::map<int, ts::Channel::Mode> modes;
    const bool single = args[0] == "render";
    if (!single && args[0] != "play")
        return fail ("render or play");
    const int fixed = single ? 4 : 3;
    if (args.size() < fixed)
        return fail ("too few arguments");
    for (int i = fixed; i < args.size(); ++i)
    {
        const auto& a = args[i];
        const auto value = i + 1 < args.size() ? args[i + 1] : juce::String();
        if (a == "--library")
            libraries.add (value);
        else if (a == "--stems")
            stems = juce::File (value);
        else if (a == "--drums")
            modes[value.getIntValue()] = ts::Channel::Mode::Drums;
        else if (a == "--melodic")
            modes[value.getIntValue()] = ts::Channel::Mode::Melodic;
        else if (a == "--rate")
            rate = value.getDoubleValue();
        else if (a == "--tail")
            tail = value.getDoubleValue();
        else
            return fail ("not understood: " + a);
        ++i;
    }

    ts::Library library;
    if (single) // one instrument for every channel and every program, drums or not
    {
        // what cannot be played fails here, and is named: a missing sample, an #include not found, no region
        const auto sfz = juce::File (args[1]).getFullPathName();
        const auto instrument = ts::readSfz (sfz.toStdString());
        ts::Player probe;
        auto errors = probe.load (instrument, rompler::sharedPool());
        if (instrument.regions.empty())
            errors.push_back ("no <region> in " + sfz.toStdString());
        for (const auto& u : instrument.unknown)
            std::cerr << "not played: " << u << "\n";
        if (!errors.empty())
        {
            for (const auto& e : errors)
                std::cerr << e << "\n";
            return 1;
        }
        const auto map = juce::File::createTempFile (".tsv");
        map.replaceWithText ("melodic * * * " + sfz + "\ndrums * * * " + sfz + "\n");
        library.add (map.getFullPathName().toStdString());
        map.deleteFile();
    }
    else
    {
        rompler::addAll (library, rompler::libraryPaths());
        rompler::addAll (library, libraries);
    }
    for (const auto& p : library.problems())
        std::cerr << "library: " << p << "\n";

    juce::MidiMessageSequence events;
    const juce::File midiFile (args[single ? 2 : 1]), outFile (args[single ? 3 : 2]);
    if (!readMidi (midiFile, events))
        return fail ("cannot read " + midiFile.getFullPathName());

    constexpr int kBlock = 128;
    std::vector<std::unique_ptr<ts::Channel>> channels;
    for (int c = 1; c <= 16; ++c)
    {
        channels.push_back (std::make_unique<ts::Channel> (library, rompler::sharedPool()));
        auto& ch = *channels.back();
        if (modes.count (c))
            ch.setMode (modes[c]);
        if (single) // an SFZ as it is: 0 dB through the channel, also after a System On, not GM's volume 100 (-4.2 dB)
            ch.setStartVolume (127);
        ch.prepare (rate, kBlock);
    }
    const double end = events.getEndTime() + tail;
    const int total = int (end * rate) + kBlock;
    std::vector<juce::AudioBuffer<float>> parts (16);
    for (auto& p : parts)
    {
        p.setSize (2, total);
        p.clear();
    }
    std::map<int, std::string> told; // channel: what it was told last
    auto settle = [&] {
        for (int c = 0; c < 16; ++c)
            while (channels[size_t (c)]->pending())
            {
                const auto problem = channels[size_t (c)]->load();
                auto& ch = *channels[size_t (c)];
                const auto text = (ch.drums() ? "drums " : "") + ch.address().text() + " -> " + (ch.instrument().empty() ? "(none)" : ch.instrument())
                                  + (problem.empty() ? "" : "  ! " + problem);
                if (ch.channel() > 0 && told[c] != text)
                    std::cout << "ch" << (c + 1) << " " << text << "\n";
                told[c] = text;
                float l[kBlock] {}, r[kBlock] {};
                ch.render (l, r, 0); // takes it up
            }
    };
    int at = 0, next = 0;
    auto renderTo = [&] (int frame) {
        while (at < frame)
        {
            const int n = std::min (kBlock, frame - at);
            for (int c = 0; c < 16; ++c)
                channels[size_t (c)]->render (parts[size_t (c)].getWritePointer (0, at), parts[size_t (c)].getWritePointer (1, at), n);
            at += n;
        }
    };
    for (; next < events.getNumEvents(); ++next)
    {
        const auto& m = events.getEventPointer (next)->message;
        renderTo (std::min (total, int (std::llround (m.getTimeStamp() * rate)))); // rounded: 8.2 s is 393599.99999 samples
        settle(); // what earlier events asked for, before this one plays
        if (m.isSysEx())
        {
            std::vector<uint8_t> raw (size_t (m.getRawDataSize()));
            std::memcpy (raw.data(), m.getRawData(), raw.size());
            for (auto& ch : channels)
                ch->midi (raw.data(), raw.size());
        }
        else if (m.getChannel() > 0)
            channels[size_t (m.getChannel() - 1)]->midi (m.getRawData(), size_t (m.getRawDataSize()));
        // an instrument is read before the next moment of sound, as a host rendering offline would
        if (next + 1 == events.getNumEvents() || events.getEventPointer (next + 1)->message.getTimeStamp() > m.getTimeStamp())
            settle();
    }
    settle();
    renderTo (total);

    juce::AudioBuffer<float> mix (2, total);
    mix.clear();
    for (int c = 0; c < 16; ++c)
    {
        for (int k = 0; k < 2; ++k)
            mix.addFrom (k, 0, parts[size_t (c)], k, 0, total);
        if (stems != juce::File() && parts[size_t (c)].getMagnitude (0, total) > 0)
        {
            stems.createDirectory();
            writeWav (stems.getChildFile (juce::String::formatted ("ch%02d.wav", c + 1)), parts[size_t (c)], rate);
        }
    }
    std::cout << "peak " << juce::String (juce::Decibels::gainToDecibels (mix.getMagnitude (0, total)), 1) << " dBFS, "
              << juce::String (total / rate, 1) << " s\n";
    return writeWav (outFile, mix, rate) ? 0 : fail ("cannot write " + outFile.getFullPathName());
}
