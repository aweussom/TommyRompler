// SPDX-License-Identifier: GPL-3.0-or-later
#include "PluginProcessor.h"

#include "Libraries.h"
#include "PluginEditor.h"

#include <windows.h>

namespace
{
/** Samples kept read beyond what is in use: a quarter of this PC's memory (8 GB of 32, 4 of 16). The longest unused go first. */
size_t poolKeep()
{
    static const size_t keep = size_t (juce::jmax (1024, juce::SystemStats::getMemorySizeInMegabytes() / 4)) * 1048576;
    return keep;
}
/** This DLL stays in the process when its last copy goes: a host that removes every track before it makes the next style's would
    otherwise unload it, and the samples with it, and read them all again (JamKomp, 2026-12-22: 0.7 s a voice against 9 ms). Once. */
void stayLoaded()
{
    static const bool pinned = [] {
        HMODULE self = nullptr;
        return GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                                   reinterpret_cast<LPCWSTR> (&poolKeep), &self) != 0;
    }();
    juce::ignoreUnused (pinned);
}

const juce::StringArray kModes { "Auto", "Melodic", "Drums" }; // saved in projects: new ones at the end
const juce::StringArray kParts { "1", "16" };

juce::String partId (int c, const char* what) { return "p" + juce::String (c + 1) + "_" + what; }

// saved in projects: the order and the ids are frozen, new ones at the end
juce::AudioProcessorValueTreeState::ParameterLayout layout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "mode", 1 }, "Mode", kModes, 0));
    l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "parts", 2 }, "Parts", kParts, 0));
    for (int c = 0; c < ts::Multi::kParts; ++c)
    {
        const auto name = "Part " + juce::String (c + 1) + " ";
        l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { partId (c, "level"), 2 }, name + "Level",
                                                            juce::NormalisableRange<float> (-60.0f, 6.0f, 0.1f), 0.0f,
                                                            juce::AudioParameterFloatAttributes().withLabel ("dB")));
        l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { partId (c, "pan"), 2 }, name + "Pan",
                                                            juce::NormalisableRange<float> (-100.0f, 100.0f, 1.0f), 0.0f));
        l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { partId (c, "mute"), 2 }, name + "Mute", false));
        l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { partId (c, "solo"), 2 }, name + "Solo", false));
    }
    return l;
}
} // namespace

juce::AudioProcessor::BusesProperties PluginProcessor::buses()
{
    auto b = BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo());
    for (int c = 1; c <= ts::Multi::kParts; ++c) // each part out on its own, when the host turns it on
        b = b.withOutput ("Part " + juce::String (c), juce::AudioChannelSet::stereo(), false);
    return b;
}

namespace
{

// an opt-in log, for finding where time goes: set TOMMYROMPLER_LOG to a file and every instance appends to it. Never from the audio
// thread (the loader watches what the audio thread counted).
void trace (const void* who, const juce::String& what)
{
    static const juce::String path = juce::SystemStats::getEnvironmentVariable ("TOMMYROMPLER_LOG", {});
    if (path.isEmpty())
        return;
    static juce::CriticalSection lock;
    const juce::ScopedLock l (lock);
    juce::File (path).appendText (juce::Time::getCurrentTime().formatted ("%H:%M:%S.") + juce::String (juce::Time::getCurrentTime().getMilliseconds()).paddedLeft ('0', 3)
                                  + " " + juce::String::toHexString ((juce::pointer_sized_int) who).getLastCharacters (5) + " " + what + "\n",
                                  false, false, "\n");
}

juce::String packed (int w)
{
    return w < 0 ? juce::String ("none")
                 : juce::String (w >> 16 & 127) + "/" + juce::String (w >> 8 & 127) + "/" + juce::String (w & 127) + ((w >> 24 & 1) ? " (drums)" : "");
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

const std::vector<ts::Item>& PluginProcessor::items()
{
    static const std::vector<ts::Item> i = library().items();
    return i;
}

void PluginProcessor::choose (int part, const ts::Item& item)
{
    const int c = part >= 0 ? part : juce::jmax (0, channel_.channel() - 1);
    send ({ uint8_t (0xB0 | c), 0, uint8_t (item.address.msb) });
    send ({ uint8_t (0xB0 | c), 32, uint8_t (item.address.lsb) });
    send ({ uint8_t (0xC0 | c), uint8_t (item.address.program) });
}

PluginProcessor::PluginProcessor()
    : AudioProcessor (buses()), Thread ("TommyRompler loader"), state (*this, nullptr, "TommyRompler", layout()),
      channel_ (library(), rompler::sharedPool()), multi_ (library(), rompler::sharedPool())
{
    stayLoaded();
    addParameter (ready_ = new juce::AudioParameterBool (juce::ParameterID { "ready", 3 }, "Ready", false,
                      juce::AudioParameterBoolAttributes().withAutomatable (false).withCategory (juce::AudioProcessorParameter::outputMeter)));
    startTimer (10);
    mode_ = state.getRawParameterValue ("mode");
    parts_ = state.getRawParameterValue ("parts");
    for (int c = 0; c < ts::Multi::kParts; ++c)
    {
        int k = 0;
        for (const char* what : { "level", "pan", "mute", "solo" })
            mix_[size_t (c)][size_t (k++)] = state.getRawParameterValue (partId (c, what));
    }
    if (wrapperType == wrapperType_Standalone) // on its own it is a sound module: all sixteen channels from a MIDI port
        state.getParameter ("parts")->setValueNotifyingHost (1.0f);
    channel_.prepare (48000, 512);
    trace (this, "made");
    startThread (juce::Thread::Priority::low);
}

PluginProcessor::~PluginProcessor()
{
    stopTimer();
    stopThread (2000);
}

bool PluginProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    if (l.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;
    for (int b = 1; b < l.outputBuses.size(); ++b)
        if (!l.outputBuses[b].isDisabled() && l.outputBuses[b] != juce::AudioChannelSet::stereo())
            return false;
    return true;
}

void PluginProcessor::makeMulti()
{
    multi_.prepare (rate_, block_);
    for (int c = 0; c < ts::Multi::kParts; ++c) // what a project had: its bank and program, as the part's channel would have had them
    {
        const auto parts = juce::StringArray::fromTokens (restore_[size_t (c)], "/", "");
        if (parts.size() != 3)
            continue;
        const uint8_t status = uint8_t (0xB0 | c), program = uint8_t (0xC0 | c);
        const uint8_t msb[] { status, 0, uint8_t (parts[0].getIntValue() & 127) }, lsb[] { status, 32, uint8_t (parts[1].getIntValue() & 127) },
            pc[] { program, uint8_t (parts[2].getIntValue() & 127) };
        multi_.midi (msb, 3);
        multi_.midi (lsb, 3);
        multi_.midi (pc, 2);
    }
    multiReady_ = true;
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor (*this); }

void PluginProcessor::send (std::initializer_list<uint8_t> bytes)
{
    const juce::ScopedLock lock (sending_);
    const auto w = fifo_.write (1);
    if (w.blockSize1 + w.blockSize2 < 1)
        return;
    auto& m = messages_[size_t (w.blockSize1 > 0 ? w.startIndex1 : w.startIndex2)];
    m.size = int (std::min<size_t> (bytes.size(), 3));
    std::copy_n (bytes.begin(), m.size, m.bytes.begin());
}

juce::String PluginProcessor::instrumentName (int part) const
{
    const juce::SpinLock::ScopedLockType lock (names_);
    return part < 0 ? name_ : partNames_[size_t (part)];
}

void PluginProcessor::named()
{
    const auto name = [] (const ts::Channel& c) { // the label's name for its address, else the file's
        const auto& path = c.instrument();
        if (const auto labelled = library().nameOf (c.address(), c.drums()); !labelled.empty() && !path.empty())
            return juce::String::fromUTF8 (labelled.c_str());
        return path.empty() ? juce::String() : juce::File (juce::String::fromUTF8 (path.c_str())).getFileNameWithoutExtension();
    };
    juce::String one = name (channel_);
    std::array<juce::String, 16> parts;
    if (multiReady_)
        for (int c = 0; c < ts::Multi::kParts; ++c)
            parts[size_t (c)] = name (multi_.part (c));
    const juce::SpinLock::ScopedLockType lock (names_);
    name_ = one;
    partNames_ = parts;
}

bool PluginProcessor::allLoaded() const
{
    if (!sixteen())
        return !channel_.pending();
    return multiReady_.load() && !multi_.pending();
}

void PluginProcessor::updateReady()
{
    if (const bool ready = allLoaded(); ready != ready_->get())
        ready_->setValueNotifyingHost (ready ? 1.0f : 0.0f);
}

void PluginProcessor::loadNow()
{
    const juce::ScopedLock lock (loading_);
    while (channel_.pending())
    {
        const int w = channel_.wanted();
        const auto t = juce::Time::getMillisecondCounterHiRes();
        const auto problem = channel_.load();
        if (!problem.empty())
            DBG ("TommyRompler: " << problem);
        trace (this, "channel " + juce::String (channel_.channel()) + " read " + packed (w) + " in " + juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t))
                         + " ms: " + juce::String (channel_.instrument()) + (problem.empty() ? juce::String() : " PROBLEM " + juce::String (problem)));
    }
    if (multiReady_ && multi_.pending())
        if (const auto problems = multi_.load(); !problems.empty())
            DBG ("TommyRompler: " << problems);
    named();
    rompler::sharedPool().trim (poolKeep()); // what no copy uses any more goes, the oldest first, past a quarter of the memory
}

void PluginProcessor::run()
{
    int playing = -9, played = 0, waited = 0;
    while (!threadShouldExit())
    {
        if (const int p = channel_.playing(); p != playing) // what the audio thread counted, into the log
            trace (this, "channel " + juce::String (channel_.channel()) + " plays " + packed (playing = p));
        if (const int n = channel_.notesWaited(); n != waited)
            trace (this, "channel " + juce::String (channel_.channel()) + ": " + juce::String (n - waited) + " note(s) left out, waiting for " + packed (channel_.wanted())),
                waited = n;
        if (const int n = channel_.notesPlayed(); n != played)
        {
            if (played == 0)
                trace (this, "channel " + juce::String (channel_.channel()) + ": first note played");
            played = n;
        }
        if (sixteen() && !multiReady_)
        {
            const juce::ScopedLock lock (loading_);
            makeMulti();
            named();
        }
        if (channel_.pending() || (multiReady_ && multi_.pending()))
            loadNow();
        wait (10);
    }
}

void PluginProcessor::prepareToPlay (double rate, int block)
{
    trace (this, "prepareToPlay " + juce::String (rate) + " Hz, " + juce::String (block));
    const juce::ScopedLock lock (loading_);
    rate_ = rate;
    block_ = block;
    channel_.prepare (rate, block);
    if (multiReady_)
        multi_.prepare (rate, block);
    else if (sixteen())
        makeMulti();
}

void PluginProcessor::deliver (const uint8_t* data, size_t size)
{
    if (sixteen())
    {
        if (multiReady_)
            multi_.midi (data, size);
    }
    else
        channel_.midi (data, size);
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
    const bool many = sixteen();
    if (many && !multiReady_ && offline) // offline nothing may be lost: the parts are made here, before the first sound
    {
        const juce::ScopedLock lock (loading_);
        makeMulti();
    }
    std::array<float*, 2 * ts::Multi::kParts> outs {};
    if (many)
    {
        for (int c = 0; c < ts::Multi::kParts; ++c)
        {
            auto& m = multi_.mix (c);
            const auto& p = mix_[size_t (c)];
            m.gain = juce::Decibels::decibelsToGain (p[0]->load(), -60.0f);
            m.pan = p[1]->load() / 100.0f;
            m.mute = p[2]->load() > 0.5f;
            m.solo = p[3]->load() > 0.5f;
            if (const auto* bus = getBus (false, c + 1); bus != nullptr && bus->isEnabled() && bus->getNumberOfChannels() == 2)
            {
                const int first = getChannelIndexInProcessBlockBuffer (false, c + 1, 0);
                if (first + 1 < buffer.getNumChannels())
                    outs[size_t (2 * c)] = buffer.getWritePointer (first), outs[size_t (2 * c + 1)] = buffer.getWritePointer (first + 1);
            }
        }
    }
    const auto pending = [&] { return many ? multiReady_.load() && multi_.pending() : channel_.pending(); };
    const auto load = [&] { // offline: read, and take up at once
        loadNow();
        if (many && multiReady_)
            while (multi_.pending())
            {
                multi_.render (nullptr, nullptr, nullptr, 0);
                loadNow();
            }
    };
    const auto render = [&] (int from, int n) {
        if (!many)
            channel_.render (l + from, r + from, n);
        else if (multiReady_)
        {
            std::array<float*, 2 * ts::Multi::kParts> at {};
            for (size_t k = 0; k < at.size(); ++k)
                at[k] = outs[k] != nullptr ? outs[k] + from : nullptr;
            multi_.render (l + from, r + from, at.data(), n);
        }
    };
    { // what the panel sent, first
        const auto r = fifo_.read (fifo_.getNumReady());
        for (int k = 0; k < r.blockSize1 + r.blockSize2; ++k)
        {
            const auto& m = messages_[size_t (k < r.blockSize1 ? r.startIndex1 + k : r.startIndex2 + k - r.blockSize1)];
            deliver (m.bytes.data(), size_t (m.size));
        }
    }
    int at = 0, systemOnSent = -1;
    for (auto it = midi.begin(); it != midi.end(); ++it) // each event on its own frame
    {
        const auto meta = *it;
        const int when = juce::jlimit (0, buffer.getNumSamples(), meta.samplePosition);
        if (when > at)
        {
            if (offline && pending()) // offline the instrument is read before the next sound: nothing is lost
                load();
            render (at, when - at);
        }
        at = std::max (at, when);
        if (meta.samplePosition != systemOnSent) // a System On goes first among the events at its moment (ts::Channel::isSystemOn)
        {
            systemOnSent = meta.samplePosition;
            for (auto j = it; j != midi.end() && (*j).samplePosition == meta.samplePosition; ++j)
                if (ts::Channel::isSystemOn ((*j).data, size_t ((*j).numBytes)))
                    deliver ((*j).data, size_t ((*j).numBytes));
        }
        if (ts::Channel::isSystemOn (meta.data, size_t (meta.numBytes)))
            continue;
        if (offline && meta.numBytes >= 3 && (meta.data[0] & 0xF0) == 0x90 && meta.data[2] > 0) // offline a first note asks for its sound and gets it
        {
            if (!many)
                channel_.wake();
            else if (multiReady_)
                multi_.part (meta.data[0] & 0x0F).wake();
        }
        if (offline && pending())
            load();
        deliver (meta.data, size_t (meta.numBytes));
    }
    if (offline && pending())
        load();
    if (buffer.getNumSamples() > at)
        render (at, buffer.getNumSamples() - at);
    if (ready_->get() && !allLoaded())
        updateReady();
}

void PluginProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto tree = state.copyState();
    const auto a = channel_.address();
    tree.setProperty ("channel", channel_.channel(), nullptr);
    if (!channel_.asleep()) // nothing asked for: nothing to read again
        tree.setProperty ("address", juce::String (a.text()), nullptr);
    for (int c = 0; c < ts::Multi::kParts; ++c) // the sixteen parts' instruments, when they are in use
        if (multiReady_)
        {
            if (!multi_.part (c).asleep())
                tree.setProperty ("part" + juce::String (c + 1), juce::String (multi_.part (c).address().text()), nullptr);
        }
        else if (restore_[size_t (c)].isNotEmpty())
            tree.setProperty ("part" + juce::String (c + 1), restore_[size_t (c)], nullptr);
    if (const auto xml = tree.createXml())
        copyXmlToBinary (*xml, dest);
}

void PluginProcessor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || !xml->hasTagName (state.state.getType()))
        return;
    const auto tree = juce::ValueTree::fromXml (*xml);
    trace (this, "setStateInformation channel " + tree.getProperty ("channel").toString() + " address " + tree.getProperty ("address").toString());
    state.replaceState (tree);
    {
        suspendProcessing (true); // first, then the loader's lock: offline the audio thread takes that lock too
        {
            const juce::ScopedLock lock (loading_);
            for (int c = 0; c < ts::Multi::kParts; ++c)
                restore_[size_t (c)] = tree.getProperty ("part" + juce::String (c + 1)).toString();
            if (multiReady_) // in use already: given now
            {
                multiReady_ = false;
                makeMulti();
            }
        }
        suspendProcessing (false);
    }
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
    trace (this, "setStateInformation done");
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PluginProcessor(); }
