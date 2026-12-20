// SPDX-License-Identifier: MIT
// Channel.h - one MIDI channel of a GM/XG synth: bank select and program choose an instrument from a Library; the controllers, the pitch
// bend and the drum kit's levels carry over to the next instrument; GM and XG System On start afresh.
//
// Threads: midi() and render() on the audio thread, which allocates nothing and reads no file. A program change there only says what
// is wanted; load() reads it, on another thread (a plug-in), or in between (offline, a command line), and render() takes it up.
// One loader at a time.
#pragma once

#include "Library.h"
#include "Player.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

namespace ts
{
class Channel
{
public:
    enum class Mode { Auto, Melodic, Drums }; // Auto: drums on channels 9 and 10 (as Yamaha's styles have them) and for bank 126 or 127

    Channel (const Library& library, SamplePool& pool) : library_ (library), pool_ (pool) {}
    ~Channel();

    void setMode (Mode m); // on the audio thread, or with it stopped
    /** The volume (CC7) at the start and after GM or XG System On: GM's 100, or 127 to play an SFZ as it is. Before prepare(). */
    void setStartVolume (int v) { startVolume_ = v; }
    void prepare (double rate, int maxBlock);

    /** GM or XG System On. A host gives one first among messages at the same moment: a song's two tracks may put it after the bank and
        program at the same tick, and it would wipe them. */
    static bool isSystemOn (const uint8_t* d, size_t size);
    /** One MIDI message: a channel message (its channel is taken as this one's), or a whole SysEx from F0 to F7. A note waits for its
        instrument: until the one wanted is read and taken up, it is not played (nothing else is played in its place). */
    void midi (const uint8_t* data, size_t size);
    /** Adds n frames to l and r. */
    void render (float* l, float* r, int n);

    /** True if an instrument is wanted that load() has not yet read. */
    bool pending() const { return !asleep_.load() && wanted_.load() != loaded_.load(); }
    /** True until the channel is asked for a sound: a program change, or a note (it then wants what its bank and program say). A
        fresh channel, and one after a GM or XG System On, reads nothing before that: JamKomp's three instances each read a piano
        nobody played, 3.7 s at 48 kHz (2026-12-20). */
    bool asleep() const { return asleep_.load(); }
    /** Asks for the sound now, as a note would: offline, before a note that must not wait. */
    void wake() { asleep_.store (false); }
    /** Reads the wanted instrument and hands it to the audio thread. Returns what went wrong, or "". Not on the audio thread. */
    std::string load();

    int channel() const { return channel_; } // 1..16, 0 before any message
    /** Which channel this is, before any message: drums or not, and the drum setup, follow it. */
    void setChannel (int c);
    Address address() const;                 // the wanted one
    bool drums() const;
    const std::string& instrument() const { return path_; } // the loader's last; "" if none fitted
    int voicesSounding() const { return current_ != nullptr ? current_->voicesSounding() : 0; }
    /** For a log, read from any thread: note-ons played and left out (waiting for their instrument) so far, and the address the
        audio thread's instrument plays (packed as wanted; negative: none yet). */
    int notesPlayed() const { return played_.load (std::memory_order_relaxed); }
    int notesWaited() const { return waited_.load (std::memory_order_relaxed); }
    int playing() const { return heldFor_.load(); }
    int wanted() const { return wanted_.load(); }

private:
    void want (Address a);
    void reset (); // GM or XG System On, and at the start
    void apply (Player& p) const;
    void takeUp(); // the audio thread takes a newly read instrument

    const Library& library_;
    SamplePool& pool_;
    Mode mode_ = Mode::Auto;
    double rate_ = 48000;
    int block_ = 512;
    bool started_ = false;
    int startVolume_ = 100;
    int channel_ = 0;
    int msb_ = 0, lsb_ = 0, program_ = 0;
    std::array<int, 128> cc_ {};
    int bend_ = 8192;
    struct DrumKey
    {
        float gain = 1;                       // level, squared
        int coarse = 0, fine = 0;             // semitones, cents
        float pan = Player::kKeyPanOwn;       // -1..1, or the kit's own, or random
    };
    std::array<std::array<DrumKey, 128>, 2> setupKeys_ {}; // the two XG drum setups, kept whichever channel is this one
    DrumKey drumKey (int key) const;
    void applyKey (Player& p, int key) const;
    void applyKeys();
    std::array<int, 16> partMode_ {}; // XG part mode by channel: -1 none said, 0 normal, 1 drum, 2 drum setup 1 (4C 30), 3 setup 2 (4C 31)
    int setup() const;                // which drum setup is this channel's, or -1

    // what is wanted, packed (msb << 16 | lsb << 8 | program, + 1 << 24 for drums); what load() read last
    std::atomic<int> wanted_ { -1 }, loaded_ { -2 };
    Player* current_ = nullptr;                                      // the audio thread's
    int nextFor_ = -1;                                               // what next_ was read for (written before next_)
    std::atomic<int> heldFor_ { -3 };                                // what current_ plays: a note for anything else waits
    std::atomic<Player*> next_ { nullptr }, retired_ { nullptr };    // handed over, and handed back to be deleted
    std::string path_; // the loader's
    std::pair<int, int> keys_ { 0, 127 }; // the loader's: the keys path_ plays at its address
    bool handed_ = false;
    std::atomic<int> played_ { 0 }, waited_ { 0 }; // note-ons, for a log
    std::atomic<bool> asleep_ { true };
};
} // namespace ts
