// SPDX-License-Identifier: GPL-3.0-or-later
// PluginProcessor.h - TommyRompler: a GM/XG synth. "Parts" 1: one MIDI channel, one copy per track (as JJazzLab uses it). "Parts" 16:
// all sixteen channels in one copy, as a sound module or a multi-timbral sampler, each part with its level, pan, mute and solo, into the
// mix or out on an output of its own ("Part 1" .. "Part 16", off until the host turns them on). Bank select and program choose the
// instrument from the libraries (Libraries.h); it is read on a thread of its own, or at once when the host renders offline.
#pragma once

#include <Multi.h>

#include <juce_audio_processors/juce_audio_processors.h>

class PluginProcessor final : public juce::AudioProcessor, private juce::Thread, private juce::Timer
{
public:
    PluginProcessor();
    ~PluginProcessor() override;

    juce::AudioProcessorValueTreeState state;
    ts::Channel& channel() { return channel_; }
    ts::Multi& multi() { return multi_; }
    bool multiReady() const { return multiReady_.load(); } // sixteen parts chosen and made ready by the loader
    bool sixteenParts() const { return sixteen(); }
    /** A channel message from the panel (a bank or a program), played at the start of the next block. Any thread but the audio thread's. */
    void send (std::initializer_list<uint8_t> bytes);
    /** What a part plays (0..15), or the one channel's (-1): its file's name, "" if none fitted. For the panel. */
    juce::String instrumentName (int part) const;
    /** The library every copy shares, read once in a process. */
    static const ts::Library& library();
    /** What the library can play, for the browser: read once with it. */
    static const std::vector<ts::Item>& items();
    /** Plays an item on a part (0..15), or on the one channel (-1): its bank MSB, LSB and program, as a host would send them. */
    void choose (int part, const ts::Item&);

    void prepareToPlay (double rate, int block) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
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
    static BusesProperties buses();
    void run() override; // the loader
    void loadNow();
    // "Ready": a read-only parameter, last, not in the state; on when everything asked for can sound. processBlock takes it off with
    // the block that first sees something missing; the message thread's timer puts it on, also while no block is processed.
    bool allLoaded() const;
    void updateReady();
    void timerCallback() override { updateReady(); }
    juce::AudioParameterBool* ready_ = nullptr;
    bool sixteen() const { return parts_->load() > 0.5f; }
    void makeMulti(); // the loader's (or offline the audio thread's): prepares the sixteen parts, then gives them what a project had
    void deliver (const uint8_t* data, size_t size);

    ts::Channel channel_;
    ts::Multi multi_;
    std::atomic<bool> multiReady_ { false };
    double rate_ = 48000;
    int block_ = 512;
    std::array<juce::String, 16> restore_; // the addresses a project had for the sixteen parts, until they are made
    void named(); // the loader's: what each part plays, for the panel
    mutable juce::SpinLock names_;
    juce::String name_;
    std::array<juce::String, 16> partNames_;
    struct Message
    {
        std::array<uint8_t, 3> bytes {};
        int size = 0;
    };
    juce::AbstractFifo fifo_ { 256 };
    std::array<Message, 256> messages_;
    juce::CriticalSection sending_; // more than one sender
    std::atomic<float>* mode_ = nullptr;
    std::atomic<float>* parts_ = nullptr;
    std::array<std::array<std::atomic<float>*, 4>, 16> mix_ {}; // each part's level (dB), pan, mute, solo
    int modeSet_ = -1;
    juce::CriticalSection loading_; // the loader thread, or offline the audio thread: one at a time
};
