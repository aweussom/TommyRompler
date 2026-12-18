// SPDX-License-Identifier: GPL-3.0-or-later
// Browser.h - choosing what a part plays, as a keyboard's voice buttons do: the categories along the top, their types below them, the
// instruments in a list. Categories, types and names come from the libraries' labels (engine/Library.h); nothing here knows an
// instrument maker. A click plays the choice at once (bank MSB, LSB and program on the part's channel); the browser stays open.
#pragma once

#include <Library.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

class Browser final : public juce::Component, private juce::ListBoxModel
{
public:
    /** items: what the libraries have; choose: called with the one clicked; close: the browser is done. */
    Browser (const std::vector<ts::Item>& items, std::function<void (const ts::Item&)> choose, std::function<void()> close);

    /** Which part it chooses for, and what that part plays now (shown selected; its category opened). */
    void show (const juce::String& title, ts::Address now, bool drums);

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    /** The category an item is shown under: its label's, else Drum Kit or Other. */
    static juce::String categoryOf (const ts::Item&);

private:
    int getNumRows() override { return int (shown_.size()); }
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void returnKeyPressed (int row) override;

    void pick (int row);
    void openCategory (const juce::String&);
    void openType (const juce::String&);
    void filter();
    void layoutButtons (juce::OwnedArray<juce::TextButton>&, juce::Rectangle<int>);

    const std::vector<ts::Item>& items_;
    std::function<void (const ts::Item&)> choose_;
    std::function<void()> close_;
    juce::String title_, category_, type_;
    ts::Address now_;
    bool nowDrums_ = false;
    juce::StringArray categories_;
    juce::OwnedArray<juce::TextButton> categoryButtons_, typeButtons_;
    juce::TextEditor search_;
    juce::TextButton closeButton_ { "Close" };
    juce::ListBox list_ { "instruments", this };
    std::vector<const ts::Item*> shown_;
};
