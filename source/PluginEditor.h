// SPDX-License-Identifier: GPL-3.0-or-later
// PluginEditor.h - TommyRompler's panel: with sixteen parts a rack, one row a part, as a multi-timbral sampler has it (its channel, what
// it plays, bank and program, level, pan, mute, solo, where it goes out, a meter); with one, the channel and what it plays.
#pragma once

#include "Browser.h"
#include "PluginProcessor.h"

#include <LookAndFeel.h>

class PluginEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit PluginEditor (PluginProcessor&);
    ~PluginEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    /** Opens the browser for a part (0..15), or for the one channel (-1). */
    void browse (int part);

private:
    using State = juce::AudioProcessorValueTreeState;
    struct Clickable final : juce::Label // what a part plays: a click opens the browser
    {
        std::function<void()> onClick;
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (onClick && e.mouseWasClicked())
                onClick();
        }
    };
    struct Row
    {
        juce::Label number, out;
        Clickable name;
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
    Clickable single_; // with one part: what it plays
    juce::TextButton chooseSingle_ { "Choose..." };
    std::unique_ptr<Browser> browser_;
    int browsing_ = -2; // the part the browser chooses for; -2: closed
    std::array<std::unique_ptr<Row>, 16> rows_;
    bool shownSixteen_ = false;
};
