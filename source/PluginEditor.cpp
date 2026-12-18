// SPDX-License-Identifier: GPL-3.0-or-later
#include "PluginEditor.h"

namespace
{
constexpr int kMargin = 14, kHeader = 58, kRow = 30, kHeading = 22;
// the rack's columns, left to right: x and width
constexpr int kNumberX = kMargin, kNumberW = 34, kNameX = kNumberX + kNumberW + 6, kNameW = 250, kBankX = kNameX + kNameW + 8, kBankW = 86,
              kProgramX = kBankX + kBankW + 6, kProgramW = 74, kLevelX = kProgramX + kProgramW + 12, kLevelW = 170,
              kPanX = kLevelX + kLevelW + 8, kPanW = 110, kMuteX = kPanX + kPanW + 10, kButtonW = 28, kSoloX = kMuteX + kButtonW + 4,
              kOutX = kSoloX + kButtonW + 10, kOutW = 58, kMeterX = kOutX + kOutW + 6, kMeterW = 60, kWidth = kMeterX + kMeterW + kMargin;

juce::String partId (int c, const char* what) { return "p" + juce::String (c + 1) + "_" + what; }
} // namespace

PluginEditor::PluginEditor (PluginProcessor& p) : AudioProcessorEditor (p), processor_ (p)
{
    setLookAndFeel (&look_);
    parts_.addItemList (p.state.getParameter ("parts")->getAllValueStrings(), 1);
    parts_.setTooltip ("1: one MIDI channel, one copy per track. 16: all sixteen channels in this one copy, as a sound module.");
    addAndMakeVisible (parts_);
    partsAttachment_ = std::make_unique<State::ComboBoxAttachment> (p.state, "parts", parts_);
    mode_.addItemList (p.state.getParameter ("mode")->getAllValueStrings(), 1);
    mode_.setTooltip ("With one part: Auto takes channels 9 and 10, and banks 126 and 127, as drums.");
    addAndMakeVisible (mode_);
    modeAttachment_ = std::make_unique<State::ComboBoxAttachment> (p.state, "mode", mode_);
    single_.setColour (juce::Label::textColourId, tw::colours::text);
    single_.onClick = [this] { browse (-1); };
    single_.setMouseCursor (juce::MouseCursor::PointingHandCursor);
    addAndMakeVisible (single_);
    chooseSingle_.setTooltip ("Choose what this channel plays, by category.");
    chooseSingle_.onClick = [this] { browse (-1); };
    addAndMakeVisible (chooseSingle_);
    browser_ = std::make_unique<Browser> (
        PluginProcessor::items(), [this] (const ts::Item& item) { processor_.choose (browsing_, item); },
        [this] {
            browsing_ = -2;
            browser_->setVisible (false);
        });
    addChildComponent (*browser_);

    for (int c = 0; c < 16; ++c)
    {
        auto& row = *(rows_[size_t (c)] = std::make_unique<Row>());
        row.number.setText (juce::String (c + 1), juce::dontSendNotification);
        row.number.setJustificationType (juce::Justification::centred);
        row.number.setColour (juce::Label::textColourId, tw::colours::text);
        row.name.setColour (juce::Label::textColourId, tw::colours::text);
        row.name.setTooltip ("What this channel plays. Click to choose, by category.");
        row.name.onClick = [this, c] { browse (c); };
        row.name.setMouseCursor (juce::MouseCursor::PointingHandCursor);
        row.out.setColour (juce::Label::textColourId, tw::colours::dim);
        row.out.setJustificationType (juce::Justification::centred);
        row.out.setTooltip ("Where it goes: the mix, or an output of its own when the host turns that on.");
        for (auto* number : { &row.bank, &row.program })
        {
            number->setSliderStyle (juce::Slider::IncDecButtons);
            number->setTextBoxStyle (juce::Slider::TextBoxLeft, false, 40, kRow - 8);
            number->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        }
        row.bank.setRange (0, 127, 1);
        row.bank.setTooltip ("Bank select (MSB). Drums are 127 (and 126 for SFX), also on channel 10.");
        row.program.setRange (1, 128, 1);
        row.program.setTooltip ("The program, 1 to 128 as GM counts them.");
        row.bank.onValueChange = [this, c] { // a bank takes effect with the next program change: it is sent with it
            auto& r = *rows_[size_t (c)];
            processor_.send ({ uint8_t (0xB0 | c), 0, uint8_t (r.bank.getValue()) });
            processor_.send ({ uint8_t (0xB0 | c), 32, 0 });
            processor_.send ({ uint8_t (0xC0 | c), uint8_t (int (r.program.getValue()) - 1) });
        };
        row.program.onValueChange = [this, c] {
            auto& r = *rows_[size_t (c)];
            processor_.send ({ uint8_t (0xC0 | c), uint8_t (int (r.program.getValue()) - 1) });
        };
        row.level.setSliderStyle (juce::Slider::LinearHorizontal);
        row.level.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, kRow - 8);
        row.level.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        row.level.setTooltip ("Level, in dB. Double-click: 0 dB.");
        row.pan.setSliderStyle (juce::Slider::LinearHorizontal);
        row.pan.setTextBoxStyle (juce::Slider::TextBoxRight, false, 40, kRow - 8);
        row.pan.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        row.pan.setTooltip ("Pan, -100 left to 100 right. Double-click: the middle.");
        for (auto* s : { &row.bank, &row.program, &row.level, &row.pan })
        {
            s->setColour (juce::Slider::textBoxTextColourId, tw::colours::text);
            s->setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        }
        row.mute.setClickingTogglesState (true);
        row.mute.setTooltip ("Mute");
        row.solo.setClickingTogglesState (true);
        row.solo.setTooltip ("Solo: only the parts with solo on are heard");
        for (auto* button : { &row.mute, &row.solo })
            button->setColour (juce::TextButton::buttonOnColourId, tw::colours::accent);
        for (juce::Component* part : std::initializer_list<juce::Component*> { &row.number, &row.name, &row.bank, &row.program, &row.level,
                                                                              &row.pan, &row.mute, &row.solo, &row.out })
            addChildComponent (part);
        row.levelAttachment = std::make_unique<State::SliderAttachment> (p.state, partId (c, "level"), row.level);
        row.panAttachment = std::make_unique<State::SliderAttachment> (p.state, partId (c, "pan"), row.pan);
        row.muteAttachment = std::make_unique<State::ButtonAttachment> (p.state, partId (c, "mute"), row.mute);
        row.soloAttachment = std::make_unique<State::ButtonAttachment> (p.state, partId (c, "solo"), row.solo);
        row.level.setDoubleClickReturnValue (true, 0.0);
        row.pan.setDoubleClickReturnValue (true, 0.0);
    }
    setSize (kWidth, kHeader + kHeading + 16 * kRow + kMargin);
    timerCallback();
    startTimerHz (20);
}

PluginEditor::~PluginEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void PluginEditor::browse (int part)
{
    browsing_ = part;
    const bool drums = part >= 0 ? processor_.multi().part (part).drums() : processor_.channel().drums();
    const auto a = part >= 0 ? processor_.multi().part (part).address() : processor_.channel().address();
    browser_->show (part >= 0 ? "Channel " + juce::String (part + 1) : juce::String ("The channel"), a, drums);
    browser_->setBounds (getLocalBounds());
    browser_->setVisible (true);
    browser_->toFront (true);
}

void PluginEditor::layout()
{
    if (browsing_ != -2 && (browsing_ >= 0) != processor_.sixteenParts()) // the parts changed under it
    {
        browser_->setVisible (false);
        browsing_ = -2;
    }
    const bool sixteen = processor_.sixteenParts();
    shownSixteen_ = sixteen;
    mode_.setVisible (!sixteen);
    single_.setVisible (!sixteen);
    chooseSingle_.setVisible (!sixteen);
    for (int c = 0; c < 16; ++c)
    {
        auto& row = *rows_[size_t (c)];
        const int y = kHeader + kHeading + c * kRow;
        row.number.setBounds (kNumberX, y + 2, kNumberW, kRow - 4);
        row.name.setBounds (kNameX, y + 2, kNameW, kRow - 4);
        row.bank.setBounds (kBankX, y + 3, kBankW, kRow - 6);
        row.program.setBounds (kProgramX, y + 3, kProgramW, kRow - 6);
        row.level.setBounds (kLevelX, y + 3, kLevelW, kRow - 6);
        row.pan.setBounds (kPanX, y + 3, kPanW, kRow - 6);
        row.mute.setBounds (kMuteX, y + 4, kButtonW, kRow - 8);
        row.solo.setBounds (kSoloX, y + 4, kButtonW, kRow - 8);
        row.out.setBounds (kOutX, y + 2, kOutW, kRow - 4);
        row.meterArea = { kMeterX, y + kRow / 2 - 4, kMeterW, 8 };
        for (juce::Component* part : std::initializer_list<juce::Component*> { &row.number, &row.name, &row.bank, &row.program, &row.level,
                                                                              &row.pan, &row.mute, &row.solo, &row.out })
            part->setVisible (sixteen);
    }
    repaint();
}

void PluginEditor::resized()
{
    parts_.setBounds (getWidth() - kMargin - 90, 16, 90, 26);
    mode_.setBounds (getWidth() - kMargin - 90 - 10 - 110, 16, 110, 26);
    chooseSingle_.setBounds (getWidth() - kMargin - 100, kHeader + kHeading, 100, 28);
    single_.setBounds (kMargin, kHeader + kHeading, getWidth() - 3 * kMargin - 100, 28);
    if (browser_ != nullptr)
        browser_->setBounds (getLocalBounds());
    layout();
}

void PluginEditor::paint (juce::Graphics& g)
{
    g.fillAll (tw::colours::background);
    g.setColour (tw::colours::header);
    g.fillRect (0, 0, getWidth(), kHeader - 8);
    g.setColour (tw::colours::text);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText ("TommyRompler", kMargin, 12, 300, 30, juce::Justification::centredLeft);
    g.setColour (tw::colours::dim);
    g.setFont (juce::FontOptions (tw::readable (12.0f)));
    g.drawText ("Parts", parts_.getX() - 48, 16, 44, 26, juce::Justification::centredRight);
    if (!shownSixteen_)
        return;
    const int y = kHeader;
    for (const auto& [x, w, text] : std::initializer_list<std::tuple<int, int, const char*>> {
             { kNumberX, kNumberW, "Ch" }, { kNameX, kNameW, "Instrument" }, { kBankX, kBankW, "Bank" }, { kProgramX, kProgramW, "Program" },
             { kLevelX, kLevelW, "Level" }, { kPanX, kPanW, "Pan" }, { kMuteX, 2 * kButtonW + 4, "M / S" }, { kOutX, kOutW, "Out" },
             { kMeterX, kMeterW, "" } })
        g.drawText (text, x, y, w, kHeading, x == kNumberX || x == kOutX ? juce::Justification::centred : juce::Justification::centredLeft);
    for (int c = 0; c < 16; ++c)
    {
        const auto& row = *rows_[size_t (c)];
        g.setColour (c % 2 == 0 ? tw::colours::panel : tw::colours::module);
        g.fillRect (kMargin - 4, kHeader + kHeading + c * kRow, getWidth() - 2 * kMargin + 8, kRow);
        g.setColour (tw::colours::meterOff);
        g.fillRect (row.meterArea);
        const float level = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (row.meter, -60.0f) + 60.0f) / 60.0f);
        g.setColour (row.meter > 1.0f ? tw::colours::hot : tw::colours::accent);
        g.fillRect (row.meterArea.withWidth (int (level * float (row.meterArea.getWidth()))));
    }
}

void PluginEditor::timerCallback()
{
    const bool sixteen = processor_.sixteenParts();
    if (sixteen != shownSixteen_)
        layout();
    if (!sixteen)
    {
        const auto a = processor_.channel().address();
        const auto name = processor_.instrumentName (-1);
        single_.setText ("One channel" + (processor_.channel().channel() > 0 ? " (" + juce::String (processor_.channel().channel()) + ")" : juce::String())
                             + ":  " + (name.isEmpty() ? "-" : name) + "   " + juce::String (a.text()),
                         juce::dontSendNotification);
        return;
    }
    for (int c = 0; c < 16; ++c)
    {
        auto& row = *rows_[size_t (c)];
        const auto& part = processor_.multi().part (c);
        const auto a = part.address();
        const auto name = processor_.multiReady() ? processor_.instrumentName (c) : juce::String ("...");
        row.name.setText ((part.drums() ? "[drums] " : "") + (name.isEmpty() ? juce::String ("-") : name), juce::dontSendNotification);
        if (!row.bank.isMouseOverOrDragging())
            row.bank.setValue (a.msb, juce::dontSendNotification);
        if (!row.program.isMouseOverOrDragging())
            row.program.setValue (a.program + 1, juce::dontSendNotification);
        const auto* bus = processor_.getBus (false, c + 1);
        row.out.setText (bus != nullptr && bus->isEnabled() ? "Out " + juce::String (c + 1) : juce::String ("Mix"), juce::dontSendNotification);
        const float peak = processor_.multi().mix (c).peak.exchange (0.0f);
        row.meter = std::max (peak, row.meter * 0.8f);
    }
    repaint (kMeterX, kHeader + kHeading, kMeterW, 16 * kRow);
}
