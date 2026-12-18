// SPDX-License-Identifier: GPL-3.0-or-later
// PluginProcessor.h - TommyRompler: one MIDI channel of a GM/XG synth, one copy per track. Bank select and program choose the
// instrument from the libraries (Libraries.h); it is read on a thread of its own, or at once when the host renders offline.
#pragma once

#include <Channel.h>

#include <juce_audio_processors/juce_audio_processors.h>

class PluginProcessor final : public juce::AudioProcessor, private juce::Thread
{
public:
    PluginProcessor();
    ~PluginProcessor() override;

    juce::AudioProcessorValueTreeState state;
    ts::Channel& channel() { return channel_; }
    /** The library every copy shares, read once in a process. */
    static const ts::Library& library();

    void prepareToPlay (double rate, int block) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor (*this); }
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

private:
    void run() override; // the loader
    void loadNow();

    ts::Channel channel_;
    std::atomic<float>* mode_ = nullptr;
    int modeSet_ = -1;
    juce::CriticalSection loading_; // the loader thread, or offline the audio thread: one at a time
};
