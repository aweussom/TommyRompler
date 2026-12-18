// SPDX-License-Identifier: GPL-3.0-or-later
#include "PluginProcessor.h"

#include "Libraries.h"

namespace
{
const juce::StringArray kModes { "Auto", "Melodic", "Drums" }; // saved in projects: new ones at the end

juce::AudioProcessorValueTreeState::ParameterLayout layout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "mode", 1 }, "Mode", kModes, 0));
    return l;
}

juce::File shippedLibrary()
{
    // TommyRompler.vst3/Contents/x86_64-win/TommyRompler.vst3 -> Contents/Resources/library
    return juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory().getSiblingFile ("Resources").getChildFile ("library");
}
} // namespace

const ts::Library& PluginProcessor::library()
{
    static const ts::Library l = [] {
        ts::Library made;
        rompler::addAll (made, rompler::libraryPaths (shippedLibrary()));
        for (const auto& p : made.problems())
            DBG ("TommyRompler library: " << p);
        return made;
    }();
    return l;
}

PluginProcessor::PluginProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo())), Thread ("TommyRompler loader"),
      state (*this, nullptr, "TommyRompler", layout()), channel_ (library(), rompler::sharedPool())
{
    mode_ = state.getRawParameterValue ("mode");
    channel_.prepare (48000, 512);
    startThread (juce::Thread::Priority::low);
}

PluginProcessor::~PluginProcessor() { stopThread (2000); }

bool PluginProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void PluginProcessor::loadNow()
{
    const juce::ScopedLock lock (loading_);
    while (channel_.pending())
        if (const auto problem = channel_.load(); !problem.empty())
            DBG ("TommyRompler: " << problem);
}

void PluginProcessor::run()
{
    while (!threadShouldExit())
    {
        if (channel_.pending())
            loadNow();
        wait (10);
    }
}

void PluginProcessor::prepareToPlay (double rate, int block)
{
    const juce::ScopedLock lock (loading_);
    channel_.prepare (rate, block);
}

void PluginProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    if (const int m = int (mode_->load()); m != modeSet_)
    {
        modeSet_ = m;
        channel_.setMode (ts::Channel::Mode (m));
    }
    float* l = buffer.getWritePointer (0);
    float* r = buffer.getWritePointer (1);
    const bool offline = isNonRealtime();
    int at = 0, systemOnSent = -1;
    for (auto it = midi.begin(); it != midi.end(); ++it) // each event on its own frame
    {
        const auto meta = *it;
        const int when = juce::jlimit (0, buffer.getNumSamples(), meta.samplePosition);
        if (when > at)
        {
            if (offline && channel_.pending()) // offline the instrument is read before the next sound: nothing is lost
                loadNow();
            channel_.render (l + at, r + at, when - at);
        }
        at = std::max (at, when);
        if (meta.samplePosition != systemOnSent) // a System On goes first among the events at its moment (ts::Channel::isSystemOn)
        {
            systemOnSent = meta.samplePosition;
            for (auto j = it; j != midi.end() && (*j).samplePosition == meta.samplePosition; ++j)
                if (ts::Channel::isSystemOn ((*j).data, size_t ((*j).numBytes)))
                    channel_.midi ((*j).data, size_t ((*j).numBytes));
        }
        if (ts::Channel::isSystemOn (meta.data, size_t (meta.numBytes)))
            continue;
        if (offline && channel_.pending())
            loadNow();
        channel_.midi (meta.data, size_t (meta.numBytes));
    }
    if (offline && channel_.pending())
        loadNow();
    if (buffer.getNumSamples() > at)
        channel_.render (l + at, r + at, buffer.getNumSamples() - at);
}

void PluginProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto tree = state.copyState();
    const auto a = channel_.address();
    tree.setProperty ("channel", channel_.channel(), nullptr);
    tree.setProperty ("address", juce::String (a.text()), nullptr);
    if (const auto xml = tree.createXml())
        copyXmlToBinary (*xml, dest);
}

void PluginProcessor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || !xml->hasTagName (state.state.getType()))
        return;
    const auto tree = juce::ValueTree::fromXml (*xml);
    state.replaceState (tree);
    // the instrument it had, read now, so the first notes of a song find it
    const int c = juce::jlimit (1, 16, int (tree.getProperty ("channel", 1)));
    const auto parts = juce::StringArray::fromTokens (tree.getProperty ("address").toString(), "/", "");
    if (parts.size() == 3 && int (tree.getProperty ("channel", 0)) > 0)
    {
        const uint8_t status = uint8_t (0xB0 | (c - 1)), program = uint8_t (0xC0 | (c - 1));
        const uint8_t msb[] { status, 0, uint8_t (parts[0].getIntValue() & 127) }, lsb[] { status, 32, uint8_t (parts[1].getIntValue() & 127) },
            pc[] { program, uint8_t (parts[2].getIntValue() & 127) };
        suspendProcessing (true);
        channel_.setMode (ts::Channel::Mode (int (mode_->load())));
        modeSet_ = int (mode_->load());
        channel_.midi (msb, 3);
        channel_.midi (lsb, 3);
        channel_.midi (pc, 2);
        loadNow();
        suspendProcessing (false);
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PluginProcessor(); }
