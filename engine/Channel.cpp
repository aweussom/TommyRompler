// SPDX-License-Identifier: MIT
#include "Channel.h"

#include "Sf2.h"

#include "Sfz.h"

namespace ts
{
namespace
{
int pack (Address a, bool drums) { return (drums ? 1 << 24 : 0) | a.msb << 16 | a.lsb << 8 | a.program; }
} // namespace

Channel::~Channel()
{
    delete current_;
    delete next_.exchange (nullptr);
    delete retired_.exchange (nullptr);
}

void Channel::prepare (double rate, int maxBlock)
{
    rate_ = rate;
    block_ = maxBlock;
    if (current_ != nullptr)
        current_->prepare (rate, maxBlock);
    // one read but not yet taken up (the state's voice, read before the host's first prepare) plays at this rate too: before, it kept
    // the rate it was read at, and at another output rate played at the wrong pitch
    if (Player* p = next_.load(); p != nullptr)
        p->prepare (rate, maxBlock);
    if (!started_) // the defaults, once; a mode set before keeps its choice
    {
        started_ = true;
        reset();
    }
}

Address Channel::address() const
{
    const int w = wanted_.load();
    return w < 0 ? Address {} : Address { w >> 16 & 127, w >> 8 & 127, w & 127 };
}

Channel::DrumKey Channel::drumKey (int key) const
{
    const int s = setup();
    return s < 0 ? DrumKey {} : setupKeys_[size_t (s)][size_t (key & 127)];
}

void Channel::applyKey (Player& p, int key) const
{
    const DrumKey k = drumKey (key);
    p.setKeyGain (key, k.gain);
    p.setKeyPitch (key, float (k.coarse) + float (k.fine) / 100.0f);
    p.setKeyPan (key, k.pan);
}

void Channel::applyKeys()
{
    if (current_ != nullptr)
        for (int k = 0; k < 128; ++k)
            applyKey (*current_, k);
}

int Channel::setup() const
{
    const int part = channel_ >= 1 ? partMode_[size_t (channel_ - 1)] : -1;
    if (part == 2 || part == 3)
        return part - 2;
    return channel_ == 10 ? 0 : channel_ == 9 ? 1 : -1;
}

bool Channel::drums() const
{
    if (mode_ != Mode::Auto)
        return mode_ == Mode::Drums;
    if (const int part = channel_ >= 1 ? partMode_[size_t (channel_ - 1)] : -1; part >= 0)
        return part != 0;
    if (msb_ == 120 || msb_ == 126 || msb_ == 127) // 120: General MIDI 2's rhythm bank, on any channel
        return true;
    return (channel_ == 9 || channel_ == 10) && msb_ == 0;
}

void Channel::setChannel (int c)
{
    const bool before = drums();
    channel_ = c;
    if (drums() != before)
        want ({ msb_, lsb_, program_ });
}

void Channel::want (Address a) { wanted_.store (pack (a, drums())); }

void Channel::setMode (Mode m)
{
    mode_ = m;
    want ({ msb_, lsb_, program_ });
}

void Channel::reset()
{
    msb_ = lsb_ = program_ = 0;
    cc_.fill (0);
    cc_[7] = startVolume_;
    cc_[10] = 64;
    cc_[11] = 127;
    bend_ = 8192;
    for (auto& s : setupKeys_)
        s.fill (DrumKey {});
    partMode_.fill (-1);
    if (current_ != nullptr)
    {
        current_->allSoundOff();
        apply (*current_);
    }
    want ({ 0, 0, 0 });
    asleep_.store (true); // nothing read until a sound is asked for
}

void Channel::apply (Player& p) const
{
    p.resetControllers();
    for (const int n : { 7, 10, 11, 64 })
        p.controller (n, cc_[size_t (n)]);
    p.pitchBend (bend_);
    for (int k = 0; k < 128; ++k)
        applyKey (p, k);
}

bool Channel::isSystemOn (const uint8_t* d, size_t size)
{
    // GM System On F0 7E xx 09 01 F7; XG System On F0 43 1n 4C 00 00 7E 00 F7
    return size >= 6 && d[0] == 0xF0
           && ((d[1] == 0x7E && d[3] == 0x09 && d[4] == 0x01)
               || (size >= 9 && d[1] == 0x43 && (d[2] & 0xF0) == 0x10 && d[3] == 0x4C && d[4] == 0 && d[5] == 0 && d[6] == 0x7E));
}

void Channel::midi (const uint8_t* d, size_t size)
{
    if (size == 0)
        return;
    takeUp(); // an instrument read since the last block plays this note
    if (d[0] == 0xF0)
    {
        if (isSystemOn (d, size))
        {
            reset();
            return;
        }
        // XG part mode: F0 43 1n 4C 08 pp 07 mm F7, part pp (from 0, the channel it listens on): normal, drum, drum setup 1 or 2
        if (size >= 9 && d[1] == 0x43 && (d[2] & 0xF0) == 0x10 && d[3] == 0x4C && d[4] == 0x08 && d[5] < 16 && d[6] == 0x07)
        {
            const bool before = drums();
            partMode_[d[5]] = d[7] & 127;
            if (drums() != before)
                want ({ msb_, lsb_, program_ });
            applyKeys();
            return;
        }
        // XG drum setup reset: F0 43 1n 4C 00 00 7D ss F7, setup ss back to the kit as it is
        if (size >= 9 && d[1] == 0x43 && (d[2] & 0xF0) == 0x10 && d[3] == 0x4C && d[4] == 0 && d[5] == 0 && d[6] == 0x7D)
        {
            if (const int s = d[7] & 127; s < 2)
            {
                setupKeys_[size_t (s)].fill (DrumKey {});
                applyKeys();
            }
            return;
        }
        // XG drum setup: F0 43 1n 4C 3s kk pp vv F7; setup 0 (30) is channel 10's, setup 1 (31) channel 9's, or as the part mode says;
        // pp 00 coarse pitch (semitones, 40 none), 01 fine (cents), 02 level, 04 pan (00 random, 01 left .. 40 centre .. 7F right);
        // the rest (sends, filter, envelope) not yet
        if (size >= 9 && d[1] == 0x43 && (d[2] & 0xF0) == 0x10 && d[3] == 0x4C && (d[4] & 0xF0) == 0x30 && d[6] <= 0x04)
        {
            if (const int s = d[4] & 0x0F; s < 2)
            {
                DrumKey& k = setupKeys_[size_t (s)][d[5] & 127];
                const int v = d[7] & 127;
                switch (d[6])
                {
                    case 0x00: k.coarse = v - 64; break;
                    case 0x01: k.fine = v - 64; break;
                    case 0x02: k.gain = float (v * v) / (127.0f * 127.0f); break;
                    case 0x04: k.pan = v == 0 ? Player::kKeyPanRandom : std::clamp (float (v - 64) / 63.0f, -1.0f, 1.0f); break;
                    default: break; // 03, the alternate group: not yet
                }
                if (current_ != nullptr)
                    applyKey (*current_, d[5] & 127);
            }
        }
        return;
    }
    const int status = d[0] & 0xF0;
    if (status < 0x80 || status == 0xF0)
        return;
    if (const int c = (d[0] & 0x0F) + 1; c != channel_)
    {
        const bool before = drums();
        channel_ = c;
        applyKeys(); // its drum setup may follow the channel
        if (drums() != before) // drums or not may follow the channel
            want ({ msb_, lsb_, program_ });
    }
    const int a = size > 1 ? d[1] & 127 : 0, b = size > 2 ? d[2] & 127 : 0;
    Player* p = current_;
    switch (status)
    {
        case 0x90:
            // a note for an instrument not yet read waits: before, the one it had played it (the user heard "a piano sound" for a kit's
            // first bars, 2026-12-18)
            if (b > 0)
                asleep_.store (false); // the first note asks for the sound; live it waits for it
            if (p != nullptr && (b == 0 || heldFor_.load() == wanted_.load()))
            {
                b > 0 ? p->noteOn (a, b) : p->noteOff (a);
                if (b > 0)
                    played_.fetch_add (1, std::memory_order_relaxed);
            }
            else if (b > 0)
                waited_.fetch_add (1, std::memory_order_relaxed);
            break;
        case 0x80:
            if (p != nullptr)
                p->noteOff (a);
            break;
        case 0xB0:
            if (a == 0)
                msb_ = b;
            else if (a == 32)
                lsb_ = b;
            else if (a == 121)
            {
                for (const int n : { 1, 11, 64, 65, 66, 67 })
                    cc_[size_t (n)] = 0;
                cc_[11] = 127;
                bend_ = 8192;
                if (p != nullptr)
                    apply (*p);
            }
            else
            {
                cc_[size_t (a)] = b;
                if (p != nullptr)
                    p->controller (a, b);
            }
            break;
        case 0xC0:
        {
            program_ = a;
            const int before = wanted_.load();
            want ({ msb_, lsb_, program_ });
            // the keyboard starts a part's drum setup afresh at a program change; here only at another kit, so a host that sends
            // the same program again (JamKomp's before Play, a host's chase) keeps the levels the style set after it
            if (const int s = setup(); s >= 0 && drums() && wanted_.load() != before)
            {
                setupKeys_[size_t (s)].fill (DrumKey {});
                applyKeys();
            }
            asleep_.store (false);
            break;
        }
        case 0xE0:
            bend_ = a | b << 7;
            if (p != nullptr)
                p->pitchBend (bend_);
            break;
        default:
            break;
    }
}

void Channel::takeUp()
{
    if (auto* p = next_.exchange (nullptr))
    {
        if (current_ != nullptr)
            current_->allSoundOff();
        Player* old = current_;
        current_ = p;
        heldFor_.store (nextFor_);
        apply (*current_);
        if (old != nullptr)
            retired_.store (old); // the loader emptied it before it handed over p
    }
}

void Channel::render (float* l, float* r, int n)
{
    takeUp();
    if (current_ != nullptr)
        current_->render (l, r, n);
}

std::string Channel::load()
{
    const int w = wanted_.load();
    if (w == loaded_.load())
        return {};
    delete retired_.exchange (nullptr);
    if (next_.load() != nullptr) // the last one is not taken up yet: wait for it
        return {};
    loaded_.store (w);
    const Address a { w >> 16 & 127, w >> 8 & 127, w & 127 };
    const bool isDrums = (w >> 24 & 1) != 0;
    auto path = library_.find (a, isDrums);
    if (isSf2 (path)) // a SoundFont: the preset for this address in it
        path = sf2Preset (path, a.msb, a.program, isDrums);
    std::string problem;
    const auto keys = library_.keys (a, isDrums);
    if (path == path_ && keys == keys_ && handed_ && !path.empty())
    {
        heldFor_.store (w); // the same instrument under another address: it plays it already
        return {};
    }
    path_ = path;
    keys_ = keys;
    handed_ = true;
    auto player = std::make_unique<Player>();
    if (path.empty())
        problem = std::string (isDrums ? "no kit for " : "no instrument for ") + a.text();
    else
    {
        const auto instrument = isSf2 (path) ? readSf2 (path) : readSfz (path);
        const auto errors = player->load (instrument, pool_);
        player->setKeys (keys.first, keys.second);
        if (!errors.empty())
            problem = path + ": " + errors.front() + (errors.size() > 1 ? " (and " + std::to_string (errors.size() - 1) + " more)" : "");
    }
    player->prepare (rate_, block_);
    nextFor_ = w;
    next_.store (player.release());
    return problem;
}
} // namespace ts
