// SPDX-License-Identifier: GPL-3.0-or-later
// PluginProcessor.h - TommySampler: one SFZ instrument for now; the 16 channels of a GM synth come next.
#pragma once

#include <Player.h>

#include <juce_audio_processors/juce_audio_processors.h>

class PluginProcessor final : public juce::AudioProcessor
{
public:
    PluginProcessor();

    /** Loads an SFZ file. Not on the audio thread: the audio waits while it loads. Returns what went wrong. */
    std::vector<std::string> loadSfz (const juce::String& path);
    juce::String sfzPath() const { return path_; }
    ts::Player& player() { return player_; }

    void prepareToPlay (double rate, int block) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor (*this); }
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

private:
    void handle (const juce::MidiMessage&);

    ts::SamplePool pool_ { ts::makeFileReader() };
    ts::Player player_;
    juce::String path_;
    double rate_ = 48000;
    int block_ = 512;
};
