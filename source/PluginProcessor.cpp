// SPDX-License-Identifier: GPL-3.0-or-later
#include "PluginProcessor.h"

PluginProcessor::PluginProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo()))
{
}

bool PluginProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

std::vector<std::string> PluginProcessor::loadSfz (const juce::String& path)
{
    const auto instrument = ts::readSfz (path.toStdString());
    suspendProcessing (true);
    auto errors = player_.load (instrument, pool_);
    player_.prepare (rate_, block_);
    pool_.trim();
    path_ = path;
    suspendProcessing (false);
    for (const auto& name : instrument.unknown)
        errors.push_back ("not understood, left out: " + name);
    return errors;
}

void PluginProcessor::prepareToPlay (double rate, int block)
{
    rate_ = rate;
    block_ = block;
    player_.prepare (rate, block);
}

void PluginProcessor::handle (const juce::MidiMessage& m)
{
    if (m.isNoteOn())
        player_.noteOn (m.getNoteNumber(), m.getVelocity());
    else if (m.isNoteOff())
        player_.noteOff (m.getNoteNumber());
    else if (m.isController())
        player_.controller (m.getControllerNumber(), m.getControllerValue());
    else if (m.isPitchWheel())
        player_.pitchBend (m.getPitchWheelValue());
}

void PluginProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    float* l = buffer.getWritePointer (0);
    float* r = buffer.getWritePointer (1);
    int at = 0;
    for (const auto meta : midi) // each event on its own frame
    {
        const int when = juce::jlimit (0, buffer.getNumSamples(), meta.samplePosition);
        if (when > at)
            player_.render (l + at, r + at, when - at);
        at = std::max (at, when);
        handle (meta.getMessage());
    }
    if (buffer.getNumSamples() > at)
        player_.render (l + at, r + at, buffer.getNumSamples() - at);
}

void PluginProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::ValueTree state ("TommyRompler");
    state.setProperty ("sfz", path_, nullptr);
    if (const auto xml = state.createXml())
        copyXmlToBinary (*xml, dest);
}

void PluginProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size))
        if (const auto path = juce::ValueTree::fromXml (*xml).getProperty ("sfz").toString(); path.isNotEmpty())
            loadSfz (path);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PluginProcessor(); }
