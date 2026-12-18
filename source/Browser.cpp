// SPDX-License-Identifier: GPL-3.0-or-later
#include "Browser.h"

#include <LookAndFeel.h>

namespace
{
constexpr int kMargin = 12, kTitle = 34, kButton = 26, kGap = 4;
const juce::String kAll = "All";
} // namespace

juce::String Browser::categoryOf (const ts::Item& i)
{
    if (!i.category.empty())
        return juce::String::fromUTF8 (i.category.c_str());
    return i.drums ? "Drum Kit" : "Other";
}

Browser::Browser (const std::vector<ts::Item>& items, std::function<void (const ts::Item&)> choose, std::function<void()> close)
    : items_ (items), choose_ (std::move (choose)), close_ (std::move (close))
{
    for (const auto& i : items_) // in the items' order: the labels' order of categories
        categories_.addIfNotAlreadyThere (categoryOf (i));
    for (const auto& c : categories_)
    {
        auto* b = categoryButtons_.add (std::make_unique<juce::TextButton> (c));
        b->setClickingTogglesState (true);
        b->setRadioGroupId (1);
        b->setColour (juce::TextButton::buttonOnColourId, tw::colours::accent);
        b->onClick = [this, c] { openCategory (c); };
        addAndMakeVisible (b);
    }
    search_.setTextToShowWhenEmpty ("Search all", tw::colours::dim);
    search_.onTextChange = [this] { filter(); };
    search_.onEscapeKey = [this] { close_(); };
    addAndMakeVisible (search_);
    closeButton_.onClick = [this] { close_(); };
    addAndMakeVisible (closeButton_);
    list_.setRowHeight (24);
    list_.setColour (juce::ListBox::backgroundColourId, tw::colours::panel);
    addAndMakeVisible (list_);
    setWantsKeyboardFocus (true);
}

void Browser::show (const juce::String& title, ts::Address now, bool drums)
{
    title_ = title;
    now_ = now;
    nowDrums_ = drums;
    search_.clear();
    juce::String open = categories_.isEmpty() ? juce::String() : categories_[0];
    for (const auto& i : items_) // a kit's part opens on the kits, when what it plays is not in the list (GM's kit on channel 10)
        if (drums && i.drums)
        {
            open = categoryOf (i);
            break;
        }
    for (const auto& i : items_)
        if (i.address == now && i.drums == drums)
            open = categoryOf (i);
    openCategory (open);
    repaint();
}

void Browser::openCategory (const juce::String& c)
{
    category_ = c;
    for (auto* b : categoryButtons_)
        b->setToggleState (b->getButtonText() == c, juce::dontSendNotification);
    typeButtons_.clear();
    juce::StringArray types;
    for (const auto& i : items_)
        if (categoryOf (i) == c && !i.type.empty())
            types.addIfNotAlreadyThere (juce::String::fromUTF8 (i.type.c_str()));
    if (types.size() > 1)
    {
        types.insert (0, kAll);
        for (const auto& t : types)
        {
            auto* b = typeButtons_.add (std::make_unique<juce::TextButton> (t));
            b->setClickingTogglesState (true);
            b->setRadioGroupId (2);
            b->setColour (juce::TextButton::buttonOnColourId, tw::colours::accent);
            b->onClick = [this, t] { openType (t); };
            addAndMakeVisible (b);
        }
    }
    resized();
    openType (kAll);
}

void Browser::openType (const juce::String& t)
{
    type_ = t;
    for (auto* b : typeButtons_)
        b->setToggleState (b->getButtonText() == t, juce::dontSendNotification);
    filter();
}

void Browser::filter()
{
    shown_.clear();
    const auto words = juce::StringArray::fromTokens (search_.getText(), " ", "");
    int selected = -1;
    for (const auto& i : items_)
    {
        const auto name = juce::String::fromUTF8 (i.name.c_str());
        if (words.isEmpty())
        {
            if (categoryOf (i) != category_ || (type_ != kAll && juce::String::fromUTF8 (i.type.c_str()) != type_))
                continue;
        }
        else
        {
            const auto text = name + " " + categoryOf (i) + " " + juce::String::fromUTF8 (i.type.c_str());
            bool all = true;
            for (const auto& w : words)
                all = all && text.containsIgnoreCase (w);
            if (!all)
                continue;
        }
        if (i.address == now_ && i.drums == nowDrums_)
            selected = int (shown_.size());
        shown_.push_back (&i);
    }
    list_.updateContent();
    if (selected >= 0)
    {
        list_.selectRow (selected, true, true);
        list_.scrollToEnsureRowIsOnscreen (selected);
    }
    else
        list_.deselectAllRows();
    list_.repaint();
}

void Browser::layoutButtons (juce::OwnedArray<juce::TextButton>& buttons, juce::Rectangle<int> area)
{
    // as many in a line as fit, each as wide as its text
    int x = area.getX(), y = area.getY();
    for (auto* b : buttons)
    {
        const int w = juce::jmax (52, juce::GlyphArrangement::getStringWidthInt (juce::FontOptions (tw::readable (13.0f)), b->getButtonText()) + 20);
        if (x + w > area.getRight() && x > area.getX())
        {
            x = area.getX();
            y += kButton + kGap;
        }
        b->setBounds (x, y, w, kButton);
        x += w + kGap;
    }
}

void Browser::resized()
{
    auto area = getLocalBounds().reduced (kMargin);
    auto top = area.removeFromTop (kTitle);
    closeButton_.setBounds (top.removeFromRight (80).withSizeKeepingCentre (80, kButton));
    search_.setBounds (top.removeFromRight (220).withSizeKeepingCentre (210, kButton));
    const auto rows = [&] (juce::OwnedArray<juce::TextButton>& buttons) { // how many lines they take
        int lines = buttons.isEmpty() ? 0 : 1, x = 0;
        for (auto* b : buttons)
        {
            const int w = juce::jmax (52, juce::GlyphArrangement::getStringWidthInt (juce::FontOptions (tw::readable (13.0f)), b->getButtonText()) + 20);
            if (x + w > area.getWidth() && x > 0)
            {
                ++lines;
                x = 0;
            }
            x += w + kGap;
        }
        return lines;
    };
    const int categoryLines = rows (categoryButtons_), typeLines = rows (typeButtons_);
    layoutButtons (categoryButtons_, area.removeFromTop (categoryLines * (kButton + kGap)));
    area.removeFromTop (kGap);
    layoutButtons (typeButtons_, area.removeFromTop (typeLines * (kButton + kGap)));
    area.removeFromTop (kGap);
    list_.setBounds (area);
}

void Browser::paint (juce::Graphics& g)
{
    g.fillAll (tw::colours::background);
    g.setColour (tw::colours::text);
    g.setFont (juce::FontOptions (tw::readable (16.0f), juce::Font::bold));
    g.drawText (title_, kMargin, kMargin, getWidth() / 2, kTitle, juce::Justification::centredLeft);
    if (items_.empty())
    {
        g.setColour (tw::colours::dim);
        g.setFont (juce::FontOptions (tw::readable (13.0f)));
        g.drawText ("No instruments: name your library folders in %APPDATA%\\TommyRompler\\libraries.txt", getLocalBounds(), juce::Justification::centred);
    }
}

void Browser::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (row < 0 || row >= int (shown_.size()))
        return;
    const auto& i = *shown_[size_t (row)];
    if (selected)
        g.fillAll (tw::colours::accent.withAlpha (0.35f));
    else if (row % 2 == 1)
        g.fillAll (tw::colours::module);
    g.setFont (juce::FontOptions (tw::readable (13.0f)));
    g.setColour (tw::colours::text);
    g.drawText (juce::String::fromUTF8 (i.name.c_str()), 8, 0, width - 260, height, juce::Justification::centredLeft);
    g.setColour (tw::colours::dim);
    const auto where = (search_.isEmpty() ? juce::String() : categoryOf (i) + "  ") + juce::String::fromUTF8 (i.type.c_str());
    g.drawText (where, width - 250, 0, 170, height, juce::Justification::centredLeft);
    g.drawText (juce::String (i.address.text()), width - 80, 0, 72, height, juce::Justification::centredRight);
}

void Browser::listBoxItemClicked (int row, const juce::MouseEvent&) { pick (row); }

void Browser::pick (int row)
{
    if (row < 0 || row >= int (shown_.size()))
        return;
    now_ = shown_[size_t (row)]->address;
    nowDrums_ = shown_[size_t (row)]->drums;
    choose_ (*shown_[size_t (row)]);
}

void Browser::returnKeyPressed (int row) { pick (row); }

bool Browser::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey)
    {
        close_();
        return true;
    }
    return false;
}
