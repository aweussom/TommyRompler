// SPDX-License-Identifier: GPL-3.0-or-later
// PluginEditor.h - TommyRompler's panel: with sixteen parts a rack, one row a part, as a multi-timbral sampler has it (its channel, what
// it plays, bank and program, level, pan, mute, solo, where it goes out, a meter); with one, the channel and what it plays.
#pragma once

#include "PluginProcessor.h"

#include <LookAndFeel.h>

class PluginEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit PluginEditor (PluginProcessor&);
    ~PluginEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using State = juce::AudioProcessorValueTreeState;
    struct Row
    {
        juce::Label number, name, out;
        juce::Slider bank, program, level, pan;
        juce::TextButton mute { "M" }, solo { "S" };
        std::unique_ptr<State::SliderAttachment> levelAttachment, panAttachment;
        std::unique_ptr<State::ButtonAttachment> muteAttachment, soloAttachment;
        float meter = 0; // shown, falling
        juce::Rectangle<int> meterArea;
    };
    void timerCallback() override;
    void layout();

    PluginProcessor& processor_;
    tw::LookAndFeel look_;
    juce::ComboBox parts_, mode_;
    std::unique_ptr<State::ComboBoxAttachment> partsAttachment_, modeAttachment_;
    juce::Label single_; // with one part: what it plays
    std::array<std::unique_ptr<Row>, 16> rows_;
    bool shownSixteen_ = false;
};
