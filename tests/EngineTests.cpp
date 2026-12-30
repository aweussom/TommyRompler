// SPDX-License-Identifier: GPL-3.0-or-later
#include <PluginProcessor.h>
#include <PluginEditor.h>
#include <Multi.h>
#include <Player.h>
#include <Sf2.h>
#include <Sfz.h>

#include <juce_audio_formats/juce_audio_formats.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <Libraries.h>
#include <Library.h>

#include <chrono>
#include <cmath>
#include <set>

namespace
{
constexpr double kRate = 48000;

struct Out
{
    std::vector<float> l, r;
};

/** A player with the given SFZ text; samples are the made ones (*sine, *noise, *silence) unless a folder is given. */
struct Rig
{
    ts::SamplePool pool { ts::makeFileReader() };
    ts::Player player;
    std::vector<std::string> errors;

    explicit Rig (const std::string& sfz, const std::string& folder = {})
    {
        errors = player.load (ts::parseSfz (sfz, folder), pool);
        player.prepare (kRate, 512);
        player.controller (7, 127); // 0 dB through the channel
    }
    Out run (double seconds)
    {
        Out o;
        const int n = int (seconds * kRate);
        o.l.assign (size_t (n), 0.0f);
        o.r.assign (size_t (n), 0.0f);
        for (int at = 0; at < n; at += 512)
            player.render (o.l.data() + at, o.r.data() + at, std::min (512, n - at));
        return o;
    }
};

double rms (const std::vector<float>& x, double from = 0, double to = 1e9)
{
    const auto a = size_t (from * kRate), b = std::min (x.size(), size_t (to * kRate));
    double s = 0;
    for (size_t i = a; i < b; ++i)
        s += double (x[i]) * x[i];
    return b > a ? std::sqrt (s / double (b - a)) : 0;
}
double db (double x) { return 20 * std::log10 (std::max (x, 1e-12)); }

double frequency (const std::vector<float>& x, double from, double to)
{
    int crossings = 0;
    const auto a = size_t (from * kRate), b = size_t (to * kRate);
    for (size_t i = a + 1; i < b; ++i)
        crossings += (x[i - 1] < 0) != (x[i] < 0);
    return crossings / 2.0 / (to - from);
}

const std::string kVsco = "D:/devel/aweussom/cplusplus/ext/vsco2ce/VSCO-2-CE-1.1.0";
} // namespace

TEST_CASE ("Samples are kept as 16 bit: a 16-bit file exactly, a quiet or a loud lossy one to its own peak")
{
    std::vector<float> file (1000), quiet (1000), loud (1000);
    for (size_t i = 0; i < file.size(); ++i)
    {
        file[i] = float (int (i * 37 % 65536) - 32768) / 32768.0f; // every value a 16-bit file can hold, -1 included
        quiet[i] = 0.001f * float (std::sin (0.05 * double (i)));   // -60 dB, off the 16-bit grid (a decoded Ogg)
        loud[i] = 1.2f * float (std::sin (0.05 * double (i)));      // past full scale, as a lossy file can decode
    }
    for (const auto* x : { &file, &quiet, &loud })
    {
        ts::Sample s;
        const float* c[1] { x->data() };
        s.store (c, 1, int64_t (x->size()));
        CHECK (s.data[0].size() == x->size() + ts::Sample::kPad);
        CHECK (s.data[1].empty());
        float worst = 0, peak = 0;
        for (size_t i = 0; i < x->size(); ++i)
            worst = std::max (worst, std::abs (s.at (0, int64_t (i)) - (*x)[i])), peak = std::max (peak, std::abs ((*x)[i]));
        if (x == &file)
            CHECK (worst == 0.0f);
        else
            CHECK (worst <= peak / 32767.0f); // half a step of its own scale, at most a whole one
    }
}

TEST_CASE ("Note names and numbers")
{
    CHECK (ts::noteNumber ("60") == 60);
    CHECK (ts::noteNumber ("c4") == 60);
    CHECK (ts::noteNumber ("C#4") == 61);
    CHECK (ts::noteNumber ("db4") == 61);
    CHECK (ts::noteNumber ("a4") == 69);
    CHECK (ts::noteNumber ("c-1") == 0);
    CHECK (ts::noteNumber ("g9") == 127);
    CHECK (ts::noteNumber ("h4") == -1);
}

TEST_CASE ("SFZ: headers pass their opcodes down; values may hold spaces; unknown opcodes are listed")
{
    const auto i = ts::parseSfz (R"(
        // a comment
        #define $LOUD -3
        <control> default_path=Some Folder\Sub\
        <global> ampeg_release=0.5 volume=$LOUD
        <group> lovel=64 hivel=127 /* another
           comment */ brand_new_opcode=1
        <region> sample=A Sample.wav key=c4
        <region> sample=B.wav lokey=d4 hikey=e4 pitch_keycenter=d#4 volume=-6
        <group> trigger=release rt_decay=6
        <region> sample=*sine key=60
    )",
        "C:/Banks/");
    REQUIRE (i.regions.size() == 3);
    CHECK (i.regions[0].sample == "C:/Banks/Some Folder/Sub/A Sample.wav");
    CHECK (i.regions[0].lokey == 60);
    CHECK (i.regions[0].hikey == 60);
    CHECK (i.regions[0].keycenter == 60);
    CHECK (i.regions[0].lovel == 64);
    CHECK (i.regions[0].ampRelease == 0.5);
    CHECK (i.regions[0].volume == -3);
    CHECK (i.regions[1].keycenter == 63);
    CHECK (i.regions[1].volume == -6);
    CHECK (i.regions[2].sample == "*sine");
    CHECK (i.regions[2].trigger == ts::Trigger::Release);
    CHECK (i.regions[2].lovel == 1); // a new <group> starts over
    CHECK (i.unknown == std::set<std::string> { "brand_new_opcode" });
    CHECK (i.errors.empty());
}

/** A SoundFont of one preset (bank 0, program 5): a 100 Hz sine at 48 kHz, looped, root key 60, 6 dB of attenuation. */
juce::MemoryBlock tinySf2()
{
    std::vector<uint8_t> out;
    auto u16 = [] (std::vector<uint8_t>& v, int x) { v.push_back (uint8_t (x)); v.push_back (uint8_t (x >> 8)); };
    auto u32 = [&] (std::vector<uint8_t>& v, uint32_t x) { u16 (v, int (x & 0xFFFF)); u16 (v, int (x >> 16)); };
    auto name = [] (std::vector<uint8_t>& v, const char* s) { for (int i = 0; i < 20; ++i) v.push_back (uint8_t (i < int (std::strlen (s)) ? s[i] : 0)); };
    auto chunk = [&] (const char* id, const std::vector<uint8_t>& body) {
        std::vector<uint8_t> c (id, id + 4);
        u32 (c, uint32_t (body.size()));
        c.insert (c.end(), body.begin(), body.end());
        if (body.size() & 1)
            c.push_back (0);
        return c;
    };
    auto list = [&] (const char* kind, std::initializer_list<std::vector<uint8_t>> parts) {
        std::vector<uint8_t> body (kind, kind + 4);
        for (const auto& part : parts)
            body.insert (body.end(), part.begin(), part.end());
        return chunk ("LIST", body);
    };
    std::vector<uint8_t> smpl;
    for (int i = 0; i < 480 + 46; ++i)
        u16 (smpl, i < 480 ? int (std::lround (16000 * std::sin (2 * 3.14159265358979 * i / 480.0))) & 0xFFFF : 0);
    std::vector<uint8_t> phdr, pbag, pmod (10, 0), pgen, inst, ibag, imod (10, 0), igen, shdr;
    name (phdr, "Test"), u16 (phdr, 5), u16 (phdr, 0), u16 (phdr, 0), u32 (phdr, 0), u32 (phdr, 0), u32 (phdr, 0);
    name (phdr, "EOP"), u16 (phdr, 0), u16 (phdr, 0), u16 (phdr, 1), u32 (phdr, 0), u32 (phdr, 0), u32 (phdr, 0);
    u16 (pbag, 0), u16 (pbag, 0), u16 (pbag, 1), u16 (pbag, 0);
    u16 (pgen, 41), u16 (pgen, 0), u16 (pgen, 0), u16 (pgen, 0);
    name (inst, "Sine"), u16 (inst, 0), name (inst, "EOI"), u16 (inst, 1);
    u16 (ibag, 0), u16 (ibag, 0), u16 (ibag, 4), u16 (ibag, 0);
    u16 (igen, 43), igen.push_back (0), igen.push_back (127); // keyRange
    u16 (igen, 54), u16 (igen, 1);                            // sampleModes: loop
    u16 (igen, 48), u16 (igen, 150);                          // attenuation: 15 dB, at 0.4: 6 dB
    u16 (igen, 53), u16 (igen, 0);                            // sampleID
    u16 (igen, 0), u16 (igen, 0);
    name (shdr, "Sine"), u32 (shdr, 0), u32 (shdr, 480), u32 (shdr, 0), u32 (shdr, 480), u32 (shdr, 48000), shdr.push_back (60), shdr.push_back (0), u16 (shdr, 0), u16 (shdr, 1);
    name (shdr, "EOS");
    shdr.resize (shdr.size() + 26, 0);
    const auto body = list ("sdta", { chunk ("smpl", smpl) });
    const auto hydra = list ("pdta", { chunk ("phdr", phdr), chunk ("pbag", pbag), chunk ("pmod", pmod), chunk ("pgen", pgen), chunk ("inst", inst),
                                         chunk ("ibag", ibag), chunk ("imod", imod), chunk ("igen", igen), chunk ("shdr", shdr) });
    std::vector<uint8_t> riff { 's', 'f', 'b', 'k' };
    riff.insert (riff.end(), body.begin(), body.end());
    riff.insert (riff.end(), hydra.begin(), hydra.end());
    out = chunk ("RIFF", riff);
    return juce::MemoryBlock (out.data(), out.size());
}

TEST_CASE ("A SoundFont: the preset for an address, its regions, its sample at its pitch and level")
{
    juce::TemporaryFile file (".sf2");
    REQUIRE (file.getFile().replaceWithData (tinySf2().getData(), tinySf2().getSize()));
    const auto path = file.getFile().getFullPathName().replaceCharacter ('\\', '/').toStdString();
    CHECK (ts::isSf2 (path));
    CHECK (ts::sf2Preset (path, 0, 5, false) == path + "@0/5");
    CHECK (ts::sf2Preset (path, 8, 5, false) == path + "@0/5"); // another bank: bank 0's
    CHECK (ts::sf2Preset (path, 0, 7, false) == path + "@0/5"); // a program it lacks: the bank's first
    CHECK (ts::sf2Preset (path, 0, 0, true).empty());           // no kits in it
    const auto instrument = ts::readSf2 (path + "@0/5");
    INFO ((instrument.errors.empty() ? std::string() : instrument.errors.front()));
    REQUIRE (instrument.errors.empty());
    REQUIRE (instrument.regions.size() == 1);
    CHECK (instrument.regions[0].keycenter == 60);
    CHECK (instrument.regions[0].loopMode == ts::LoopMode::Continuous);
    CHECK (instrument.regions[0].loopEnd == 479);

    ts::SamplePool pool { ts::makeFileReader() };
    ts::Player player;
    CHECK (player.load (instrument, pool).empty());
    player.prepare (kRate, 512);
    player.controller (7, 127);
    player.noteOn (72, 127);
    Out o;
    o.l.assign (size_t (kRate * 0.6), 0.0f);
    o.r.assign (o.l.size(), 0.0f);
    for (size_t at = 0; at < o.l.size(); at += 512)
        player.render (o.l.data() + at, o.r.data() + at, int (std::min<size_t> (512, o.l.size() - at)));
    CHECK (std::abs (frequency (o.l, 0.1, 0.5) - 200) < 1.5);
    // a sine of 16000/32768 at 6 dB down, centred (each side at full, as the SFZ regions are)
    CHECK (std::abs (db (rms (o.l, 0.1, 0.5)) - db (16000 / 32768.0 / std::sqrt (2.0)) + 6) < 0.5);
}

TEST_CASE ("A note plays at its pitch, an octave up at twice the frequency, and bends")
{
    Rig rig ("<region> sample=*sine pitch_keycenter=60 ampeg_release=0.01");
    REQUIRE (rig.errors.empty());
    rig.player.noteOn (60, 127);
    auto o = rig.run (0.5);
    CHECK (std::abs (frequency (o.l, 0.1, 0.5) - 100) < 1.5); // counting crossings in 0.4 s: 1.25 Hz a step
    rig.player.noteOff (60);
    rig.run (0.2);
    rig.player.noteOn (72, 127);
    o = rig.run (0.5);
    CHECK (std::abs (frequency (o.l, 0.1, 0.5) - 200) < 1.5);
    rig.player.pitchBend (16383); // two semitones up
    o = rig.run (0.5);
    CHECK (std::abs (frequency (o.l, 0.1, 0.5) - 200 * std::pow (2.0, 2 / 12.0)) < 1.5);
}

TEST_CASE ("Velocity chooses the layer, and softer is quieter")
{
    Rig rig ("<region> sample=*sine lovel=1 hivel=63 volume=-20 ampeg_release=0.01 <region> sample=*sine lovel=64 hivel=127 ampeg_release=0.01");
    rig.player.noteOn (60, 127);
    const double loud = db (rms (rig.run (0.3).l, 0.1));
    rig.player.noteOff (60);
    rig.run (0.2);
    rig.player.noteOn (60, 63);
    const double soft = db (rms (rig.run (0.3).l, 0.1));
    // -20 dB, and velocity squared: 20 log10 ((63/127)^2) = -12.2 dB
    CHECK (std::abs ((loud - soft) - (20 + 12.2)) < 0.5);
}

TEST_CASE ("Round robin in turn, and by chance never the same twice running")
{
    auto levels = [] (const std::string& sfz) {
        Rig rig (sfz);
        std::vector<int> which;
        for (int n = 0; n < 12; ++n)
        {
            rig.player.noteOn (60, 127);
            const double level = db (rms (rig.run (0.05).l, 0.01));
            which.push_back (level > -10 ? 1 : level > -25 ? 2 : 3);
            rig.player.noteOff (60);
            rig.run (0.05);
        }
        return which;
    };
    const auto turn = levels ("<group> seq_length=3 <region> sample=*sine seq_position=1 <region> sample=*sine seq_position=2 volume=-15 "
                              "<region> sample=*sine seq_position=3 volume=-30");
    CHECK (turn == std::vector<int> { 1, 2, 3, 1, 2, 3, 1, 2, 3, 1, 2, 3 });
    const auto chance = levels ("<group> seq_length=3 x_seq_random=1 <region> sample=*sine seq_position=1 <region> sample=*sine seq_position=2 "
                                "volume=-15 <region> sample=*sine seq_position=3 volume=-30");
    std::set<int> seen (chance.begin(), chance.end());
    CHECK (seen.size() >= 2);
    // CC120 between songs starts the turn over
    Rig rig ("<group> seq_length=2 <region> sample=*sine seq_position=1 <region> sample=*sine seq_position=2 volume=-15");
    for (int n = 0; n < 3; ++n)
    {
        rig.player.noteOn (60, 127);
        CHECK (db (rms (rig.run (0.05).l, 0.01)) > -10);
        rig.player.controller (120, 0);
    }
}

TEST_CASE ("Within a song the round robin runs on, and x_seq_random never repeats")
{
    Rig rig ("<group> seq_length=4 x_seq_random=1 <region> sample=*sine seq_position=1 <region> sample=*sine seq_position=2 volume=-10 "
             "<region> sample=*sine seq_position=3 volume=-20 <region> sample=*sine seq_position=4 volume=-30 ampeg_release=0.005");
    int last = -1;
    std::set<int> seen;
    for (int n = 0; n < 40; ++n)
    {
        rig.player.noteOn (60, 127);
        const int level = int (std::lround (-db (rms (rig.run (0.03).l, 0.005)) / 10));
        CHECK (level != last);
        seen.insert (level);
        last = level;
        rig.player.noteOff (60);
        rig.run (0.05);
    }
    CHECK (seen.size() == 4);
}

TEST_CASE ("The release, the sustain pedal, and CC120 and CC123")
{
    Rig rig ("<region> sample=*sine ampeg_release=0.2");
    rig.player.noteOn (60, 127);
    rig.run (0.1);
    rig.player.controller (64, 127);
    rig.player.noteOff (60);
    CHECK (db (rms (rig.run (0.5).l, 0.4)) > -10); // held by the pedal
    rig.player.controller (64, 0);
    auto o = rig.run (0.5);
    CHECK (db (rms (o.l, 0, 0.05)) > -15);  // dying away
    CHECK (db (rms (o.l, 0.4, 0.5)) < -100); // 60 dB in 0.2 s: gone after 0.4
    CHECK (rig.player.voicesSounding() == 0);

    rig.player.noteOn (60, 127);
    rig.run (0.1);
    rig.player.controller (123, 0); // all notes off: a release
    o = rig.run (0.05);
    CHECK (db (rms (o.l, 0, 0.01)) > -20);
    rig.player.noteOn (62, 127);
    rig.run (0.1);
    rig.player.controller (120, 0); // all sound off: at once
    CHECK (rig.player.voicesSounding() == 0);
}

TEST_CASE ("A release of 0 is still 5 ms, so a note-off does not click")
{
    Rig rig ("<region> sample=*sine ampeg_release=0");
    rig.player.noteOn (60, 127);
    rig.run (0.1);
    rig.player.noteOff (60);
    const auto o = rig.run (0.05);
    double worst = 0;
    for (size_t i = 1; i < o.l.size(); ++i)
        worst = std::max (worst, std::abs (double (o.l[i]) - o.l[i - 1]));
    CHECK (worst < 0.02); // a 100 Hz sine at full level steps at most 0.013 a frame
    CHECK (db (rms (o.l, 0.02, 0.05)) < -60);
}

TEST_CASE ("A choke group: an open hi-hat is shut by the closed one; a release sample plays at note-off")
{
    Rig rig ("<region> sample=*noise key=46 group=1 off_by=2 <region> sample=*noise key=42 group=2 ampeg_release=0.01 "
             "<region> sample=*sine key=60 trigger=release ampeg_release=0.01");
    rig.player.noteOn (46, 127);
    rig.run (0.1);
    rig.player.noteOn (42, 127);
    rig.player.noteOff (42);
    rig.player.noteOff (46);
    rig.run (0.2);
    CHECK (rig.player.voicesSounding() == 0);
    rig.player.noteOn (60, 127);
    CHECK (rig.player.voicesSounding() == 0); // nothing at note-on
    rig.player.noteOff (60);
    CHECK (rig.player.voicesSounding() == 1);
}

TEST_CASE ("A drum in a group that shuts itself off: struck again, the first stroke rings on (as the arranger keyboard and the reference player)")
{
    Rig rig ("<region> sample=*noise key=38 group=3 off_by=3 loop_mode=one_shot ampeg_release=0.15");
    rig.player.noteOn (38, 127);
    rig.run (0.05);
    rig.player.noteOn (38, 127);
    CHECK (rig.player.voicesSounding() == 2);
}

TEST_CASE ("A key's gain, set from outside, as a drum kit's levels")
{
    Rig rig ("<region> sample=*sine ampeg_release=0.005");
    rig.player.noteOn (60, 127);
    const double full = db (rms (rig.run (0.2).l, 0.05));
    rig.player.allSoundOff();
    rig.player.setKeyGain (60, float (std::pow (64 / 127.0, 2)));
    rig.player.noteOn (60, 127);
    CHECK (std::abs (db (rms (rig.run (0.2).l, 0.05)) - full + 11.9) < 0.1);
}

TEST_CASE ("A key's pitch and place, set from outside, as a drum kit's tuning and pan")
{
    Rig rig ("<region> sample=*sine pitch_keycenter=60 ampeg_release=0.005");
    rig.player.setKeyPitch (60, 12.0f);
    rig.player.noteOn (60, 127);
    auto o = rig.run (0.5);
    CHECK (std::abs (frequency (o.l, 0.1, 0.5) - 200) < 1.5);
    rig.player.allSoundOff();
    rig.player.setKeyPitch (60, 0.0f);
    rig.player.setKeyPan (60, -1.0f); // a mono sample is placed: all left
    rig.player.noteOn (60, 127);
    o = rig.run (0.2);
    CHECK (db (rms (o.r, 0.05)) < -80);
    CHECK (db (rms (o.l, 0.05)) > -10);
    rig.player.allSoundOff();
    rig.player.setKeyPan (60, ts::Player::kKeyPanOwn); // the instrument's own place again: the centre
    rig.player.noteOn (60, 127);
    o = rig.run (0.2);
    CHECK (std::abs (db (rms (o.l, 0.05)) - db (rms (o.r, 0.05))) < 0.1);
}

TEST_CASE ("A stereo sample is moved by balance, from where its sides put it")
{
    juce::TemporaryFile wav (".wav");
    {
        juce::AudioBuffer<float> b (2, 48000); // sits left: the right side 6 dB down
        for (int i = 0; i < 48000; ++i)
        {
            const float s = float (std::sin (2 * 3.14159265358979 * 100.0 * i / 48000.0));
            b.setSample (0, i, 0.4f * s);
            b.setSample (1, i, 0.2f * s);
        }
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (wav.getFile());
        juce::WavAudioFormat f;
        auto w = f.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (48000).withNumChannels (2).withBitsPerSample (24));
        REQUIRE (w != nullptr);
        w->writeFromAudioSampleBuffer (b, 0, 48000);
    }
    Rig rig ("<region> sample=" + wav.getFile().getFullPathName().replaceCharacter ('\\', '/').toStdString() + " pitch_keycenter=60 ampeg_release=0.005");
    REQUIRE (rig.errors.empty());
    auto play = [&] (float pan) {
        rig.player.allSoundOff();
        rig.player.setKeyPan (60, pan);
        rig.player.noteOn (60, 127);
        const auto o = rig.run (0.2);
        return std::pair { db (rms (o.l, 0.05)), db (rms (o.r, 0.05)) };
    };
    const auto own = play (ts::Player::kKeyPanOwn);
    CHECK (own.first - own.second == Catch::Approx (6.0).margin (0.1)); // as recorded
    const auto centre = play (0.0f);
    CHECK (std::abs (centre.first - centre.second) < 0.1);
    const auto right = play (1.0f);
    CHECK (right.first < -80);
    CHECK (right.second - own.second == Catch::Approx (6.0).margin (0.1)); // a side is at most doubled
}

TEST_CASE ("Every VSCO 2 CE instrument reads with nothing left out and every sample there", "[vsco]")
{
    const juce::File folder (kVsco);
    if (!folder.isDirectory())
        SKIP ("VSCO 2 CE is not at " << kVsco);
    ts::SamplePool pool (ts::makeFileReader());
    int files = 0;
    for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.sfz"))
    {
        const auto instrument = ts::readSfz (f.getFullPathName().toStdString());
        INFO (f.getFileName());
        CHECK (instrument.errors.empty());
        CHECK (instrument.unknown.empty());
        CHECK (!instrument.regions.empty());
        for (const auto& r : instrument.regions)
        {
            INFO (r.sample);
            CHECK (juce::File (r.sample).existsAsFile());
        }
        ++files;
    }
    CHECK (files == 75);
}

TEST_CASE ("The library that ships names only instruments it holds: every one reads, with every sample there, as many as from the sources")
{
    // the maps in library/ point at the GM bank and VSCO beside the instruments' folder; the shipped copy holds what they use, as FLAC
    const juce::File shipped (TOMMYROMPLER_SHIPPED);
    REQUIRE (shipped.getChildFile ("made").existsAsFile());
    ts::Library library, sources;
    library.add (shipped.getFullPathName().toStdString());
    sources.add (juce::File (__FILE__).getParentDirectory().getSiblingFile ("library").getFullPathName().toStdString());
    for (const auto& problem : library.problems())
        FAIL_CHECK (problem);
    const auto items = library.items();
    CHECK (items.size() > sources.items().size()); // and the GM stand-ins for the keyboard's kits (gm-kits.tsv)
    CHECK (items.size() > 150);
    std::set<std::string> read;
    for (const auto& item : items)
    {
        INFO (item.address.text() << " " << item.sfz);
        const auto file = item.sfz.substr (0, item.sfz.find ('@')); // a SoundFont's preset: its file
        REQUIRE (juce::File (juce::String::fromUTF8 (file.c_str())).isAChildOf (shipped));
        if (!read.insert (item.sfz).second)
            continue;
        const auto instrument = ts::isSf2 (item.sfz) ? ts::readSf2 (item.sfz) : ts::readSfz (item.sfz);
        CHECK (instrument.errors.empty());
        CHECK (!instrument.regions.empty());
        for (const auto& r : instrument.regions)
        {
            INFO (r.sample);
            // never a built-in sound: the GM bank's unfinished instruments are a sine (the user heard them as a guitar, 2026-12-19)
            CHECK (r.sample.rfind ("*", 0) != 0);
            auto sampleFile = r.sample; // a SoundFont's sample, "x.sf2#n": its file ('#' is also in note names, "F#1v16.wav")
            if (const auto hash = sampleFile.rfind ('#'); hash != std::string::npos && ts::isSf2 (sampleFile.substr (0, hash)))
                sampleFile.erase (hash);
            CHECK (juce::File (juce::String::fromUTF8 (sampleFile.c_str())).existsAsFile());
        }
    }
    // every GM program and kit, at GM's bank and the keyboard's own (104), plays something
    for (int program = 0; program < 128; ++program)
    {
        INFO (program);
        CHECK (!library.find ({ 0, 0, program }, false).empty());
        CHECK (!library.find ({ 104, 0, program }, false).empty());
    }
    CHECK (!library.find ({ 0, 0, 40 }, true).empty());
    // a kit at the keyboard's own addresses plays a GM kit when no sampled kit is installed, never silence; the percussion kits
    // (bank 126) too: each has its own stand-in, its keys on the GM kit's sounds
    CHECK (!library.find ({ 127, 8, 73 }, true).empty());
    CHECK (!library.find ({ 127, 0, 0 }, true).empty());
    const auto perc = library.find ({ 126, 8, 45 }, true);
    CHECK (juce::String::fromUTF8 (perc.c_str()).contains ("126-008-045"));
    const auto kit = ts::readSfz (perc);
    std::set<int> keys;
    for (const auto& r : kit.regions)
        keys.insert (r.lokey);
    CHECK (keys.count (55) == 1); // the tambourine, its most played key
    CHECK (keys.count (69) == 1); // a shaker
    CHECK (keys.size() > 40);
}

namespace
{
/** A folder of instruments for the tests: each SFZ a sine at its own level, so the level tells which one plays. */
struct Shelf
{
    juce::TemporaryFile folder;
    explicit Shelf (const juce::String& map, std::initializer_list<std::pair<const char*, int>> instruments)
    {
        folder.getFile().createDirectory();
        for (const auto& [name, volume] : instruments)
            folder.getFile().getChildFile (name).replaceWithText ("<region> sample=*sine pitch_keycenter=60 volume=" + juce::String (volume));
        folder.getFile().getChildFile ("map.tsv").replaceWithText (map);
    }
    juce::String path (const char* name) const { return folder.getFile().getChildFile (name).getFullPathName(); }
};

double level (ts::Channel& c, double seconds = 0.1)
{
    std::vector<float> l (size_t (seconds * kRate)), r (l.size());
    for (size_t at = 0; at < l.size(); at += 512)
        c.render (l.data() + at, r.data() + at, int (std::min<size_t> (512, l.size() - at)));
    return db (rms (l, seconds / 2));
}
void send (ts::Channel& c, std::initializer_list<int> bytes)
{
    std::vector<uint8_t> m;
    for (const int b : bytes)
        m.push_back (uint8_t (b));
    if (m.size() >= 3 && (m[0] & 0xF0) == 0x90 && m[2] > 0) // as offline: a note asks for its sound first
        c.wake();
    while (c.pending()) // as offline: what is wanted is read before the next event
        c.load();
    c.midi (m.data(), m.size());
    while (c.pending())
        c.load();
}
} // namespace

TEST_CASE ("The library: the most exact entry wins, and kits come from their folders", "[library]")
{
    Shelf shelf ("$HERE = .\nmelodic * * * a.sfz\nmelodic * * 40-47 b.sfz\nmelodic * * 41 c.sfz\nmelodic 8 * 41 d.sfz\nmelodic 8 2 41 $HERE/e.sfz\n"
                 "drums 0 * * gm.sfz\nmelodic 0 0 x broken.sfz\nmelodic * * 5 missing.sfz\n",
                 { { "a.sfz", 0 }, { "b.sfz", 0 }, { "c.sfz", 0 }, { "d.sfz", 0 }, { "e.sfz", 0 }, { "gm.sfz", 0 } });
    const auto kits = shelf.folder.getFile().getChildFile ("kits");
    for (const char* kit : { "127-000-000-Standard", "127-008-073-Pop", "126-008-045-Perc" })
        kits.getChildFile (kit).createDirectory(), kits.getChildFile (kit).getChildFile (juce::String (kit) + ".sfz").replaceWithText ("<region> sample=*sine");
    ts::Library library;
    library.add (shelf.folder.getFile().getFullPathName().toStdString());
    CHECK (library.problems().size() == 2); // the broken line and the missing file, both told
    auto is = [&] (ts::Address a, bool drums, const juce::String& end) {
        INFO (a.text());
        CHECK (juce::String (library.find (a, drums)).endsWith (end));
    };
    is ({ 0, 0, 0 }, false, "a.sfz");
    is ({ 0, 0, 40 }, false, "b.sfz");
    is ({ 0, 0, 41 }, false, "c.sfz");
    is ({ 8, 0, 41 }, false, "d.sfz");
    is ({ 8, 2, 41 }, false, "e.sfz");
    is ({ 0, 0, 0 }, true, "gm.sfz");                 // GM drums: the map's own choice
    is ({ 127, 8, 73 }, true, "Pop.sfz");
    is ({ 127, 8, 25 }, true, "Pop.sfz");             // another program of the bank: its first kit
    is ({ 127, 3, 25 }, true, "Standard.sfz");        // nothing of the bank: the standard kit
    is ({ 126, 8, 45 }, true, "Perc.sfz");
    CHECK (library.find ({ 126, 0, 0 }, true).empty()); // percussion is never a stand-in
}

// Styles of GS and General MIDI 2 instruments name their sounds in banks no map has: every such part was silent ("no instrument for 69/4/25").
TEST_CASE ("The library: a bank it has nothing for plays the same program of bank 0", "[library]")
{
    Shelf shelf ("melodic 0 * 33 bass.sfz\nmelodic 0 * 25 guitar.sfz\nmelodic 8 2 25 own.sfz\nmelodic 0 0 17 organ.sfz\nmelodic 0 37 17 perc.sfz\n"
                 "melodic 0 * 27\tjazz.sfz\tkeys 0-95\n",
                 { { "bass.sfz", 0 }, { "guitar.sfz", 0 }, { "own.sfz", 0 }, { "organ.sfz", 0 }, { "perc.sfz", 0 }, { "jazz.sfz", 0 } });
    ts::Library library;
    library.add (shelf.path ("map.tsv").toStdString());
    REQUIRE (library.problems().empty());
    auto is = [&] (ts::Address a, const juce::String& end) {
        INFO (a.text());
        CHECK (juce::String (library.find (a, false)).endsWith (end));
    };
    is ({ 121, 28, 33 }, "bass.sfz");  // General MIDI 2: the melodic bank, the variation in the LSB
    is ({ 69, 4, 25 }, "guitar.sfz");  // GS: the variation in the MSB
    is ({ 8, 2, 25 }, "own.sfz");      // what the library has for the address still wins
    CHECK (library.find ({ 8, 3, 25 }, false).empty());  // bank 8 and 64 number their sounds their own way: no guess there
    CHECK (library.find ({ 64, 0, 25 }, false).empty());
    is ({ 0, 37, 17 }, "perc.sfz");
    is ({ 0, 12, 17 }, "organ.sfz");   // XG: a variation of bank 0 it lacks
    is ({ 44, 4, 17 }, "organ.sfz");
    CHECK (library.keys ({ 58, 4, 27 }, false) == std::pair { 0, 95 }); // with the keys of the one that plays
    CHECK (library.find ({ 121, 0, 99 }, false).empty());               // nothing for the program in bank 0 either: still nothing
    CHECK (library.find ({ 0, 0, 99 }, false).empty());
}

TEST_CASE ("General MIDI 2's rhythm bank (120) is a kit on any channel: its program's kit, else a kit rather than silence", "[channel]")
{
    Shelf shelf ("melodic * * * piano.sfz\n", { { "piano.sfz", 0 } });
    const auto kits = shelf.folder.getFile().getChildFile ("kits");
    for (const auto& [kit, volume] : { std::pair { "127-000-000-Standard", -12 }, std::pair { "127-000-040-Brush", -24 } })
        kits.getChildFile (kit).createDirectory(),
            kits.getChildFile (kit).getChildFile (juce::String (kit) + ".sfz").replaceWithText ("<region> sample=*sine pitch_keycenter=60 volume=" + juce::String (volume));
    ts::Library library;
    library.add (shelf.folder.getFile().getFullPathName().toStdString());
    CHECK (juce::String (library.find ({ 120, 0, 40 }, true)).endsWith ("Brush.sfz"));
    CHECK (juce::String (library.find ({ 120, 0, 99 }, true)).contains ("kits")); // no kit 99: one of the bank's
    ts::SamplePool pool { ts::makeFileReader() };
    ts::Channel c (library, pool);
    c.prepare (kRate, 512);
    send (c, { 0xB3, 7, 127 }); // channel 4: not a drum channel by its number
    send (c, { 0x93, 60, 127 });
    const double piano = level (c);
    CHECK (!c.drums());
    send (c, { 0xB3, 120, 0 });
    send (c, { 0xB3, 0, 120 });
    send (c, { 0xB3, 32, 0 });
    send (c, { 0xC3, 40 });
    CHECK (c.drums());
    send (c, { 0x93, 60, 127 });
    CHECK (level (c) - piano == Catch::Approx (-24).margin (0.5)); // the brush kit, not the piano
    send (c, { 0xB3, 120, 0 });
    send (c, { 0xB3, 0, 121 }); // the melodic bank again
    send (c, { 0xC3, 0 });
    CHECK (!c.drums());
    send (c, { 0x93, 60, 127 });
    CHECK (level (c) - piano == Catch::Approx (0).margin (0.5));
}

TEST_CASE ("A map line's keys: a GM stand-in for a Mega Voice leaves out the noises above key 95", "[library]")
{
    Shelf shelf ("melodic 8 2 3\tg.sfz\tkeys 0-95\t# a Mega Voice's stand-in\nmelodic 0 * 27\tg.sfz\nmelodic 8 2 4\tg.sfz\tkeys 9\n",
                 { { "g.sfz", 0 } });
    ts::Library library;
    library.add (shelf.path ("map.tsv").toStdString());
    CHECK (library.problems().size() == 1); // "keys 9": no range, told
    CHECK (library.keys ({ 8, 2, 3 }, false) == std::pair { 0, 95 });
    CHECK (library.keys ({ 0, 0, 27 }, false) == std::pair { 0, 127 });
    CHECK (juce::String (library.find ({ 8, 2, 3 }, false)).endsWith ("g.sfz"));
    ts::Player p;
    ts::SamplePool pool { ts::makeFileReader() };
    REQUIRE (p.load (ts::readSfz (shelf.path ("g.sfz").toStdString()), pool).empty());
    p.prepare (kRate, 256);
    p.setKeys (0, 95);
    p.noteOn (100, 100);
    CHECK (p.voicesSounding() == 0);
    p.noteOn (60, 100);
    CHECK (p.voicesSounding() == 1);
}

TEST_CASE ("The library's labels: a browser's names and categories, for the exact addresses only", "[library]")
{
    Shelf shelf ("melodic * * * any.sfz\nmelodic 0 0 1-2 two.sfz\nmelodic 8 0 5 own.sfz\n"
                 "label 8 0 5\tStrings\tLive!\tWarm Strings\nlabel 0 0 1\tPiano\tRegular\tGrand One\n"
                 "label 127 0 0\tDrum Kit\tDrums\tThe Standard\nlabel 0 0 9\tPiano\tRegular\tNot Here\n"
                 "label 0 0 2 Piano Regular Spaces\nlabel 8 0 5\tStrings\tCool!\tWarmer Strings\n",
                 { { "any.sfz", 0 }, { "two.sfz", 0 }, { "own.sfz", 0 } });
    const auto kits = shelf.folder.getFile().getChildFile ("kits");
    for (const char* kit : { "127-000-000-Standard", "127-000-001-Unlabelled" })
        kits.getChildFile (kit).createDirectory(), kits.getChildFile (kit).getChildFile (juce::String (kit) + ".sfz").replaceWithText ("<region> sample=*sine");
    ts::Library library;
    library.add (shelf.folder.getFile().getFullPathName().toStdString());
    REQUIRE (library.problems().size() == 1); // the label without tabs, told
    CHECK (juce::String (library.problems()[0]).contains ("Spaces"));

    const auto items = library.items(); // the stars give none; a range gives each; a label without an instrument gives none
    REQUIRE (items.size() == 5);
    auto at = [&] (size_t i, ts::Address a, bool drums, const char* name, const char* category, const char* type) {
        INFO (i);
        CHECK (items[i].address == a);
        CHECK (items[i].drums == drums);
        CHECK (items[i].name == name);
        CHECK (items[i].category == category);
        CHECK (items[i].type == type);
    };
    // the categories in the labels' order (Strings came first), the unlabelled last; a later label for an address wins
    at (0, { 8, 0, 5 }, false, "Warmer Strings", "Strings", "Cool!");
    at (1, { 0, 0, 1 }, false, "Grand One", "Piano", "Regular");
    at (2, { 127, 0, 0 }, true, "The Standard", "Drum Kit", "Drums");
    at (3, { 0, 0, 2 }, false, "two", "", "");                 // the file's name
    at (4, { 127, 0, 1 }, true, "Unlabelled", "", "");          // the kit folder's name after its numbers
    CHECK (library.nameOf ({ 8, 0, 5 }, false) == "Warmer Strings");
    CHECK (library.nameOf ({ 0, 0, 2 }, false).empty());
    CHECK (library.nameOf ({ 0, 0, 9 }, false).empty());  // labelled, but "any.sfz" plays there as a stand-in
    CHECK (library.nameOf ({ 127, 0, 0 }, false).empty()); // a kit's label is not an instrument's
    CHECK (juce::String (library.find ({ 8, 0, 5 }, false)).endsWith ("own.sfz")); // a label plays nothing and changes nothing
}

TEST_CASE ("A channel: the program chooses, the controllers and the kit levels carry over, GM System On starts afresh", "[channel]")
{
    Shelf shelf ("melodic * * 0 piano.sfz\nmelodic * * 33 bass.sfz\ndrums * * * kit.sfz\n", { { "piano.sfz", 0 }, { "bass.sfz", -12 }, { "kit.sfz", -24 } });
    ts::Library library;
    library.add (shelf.path ("map.tsv").toStdString());
    ts::SamplePool pool { ts::makeFileReader() };
    ts::Channel c (library, pool);
    c.prepare (kRate, 512);

    send (c, { 0xB3, 7, 127 }); // channel 4
    send (c, { 0xB3, 120, 0 });
    send (c, { 0x93, 60, 127 });
    const double piano = level (c);
    CHECK (piano > -10);
    send (c, { 0xC3, 33 });
    send (c, { 0xB3, 120, 0 });
    send (c, { 0x93, 60, 127 });
    CHECK (level (c) - piano == Catch::Approx (-12).margin (0.5)); // the bass, at the volume set before
    send (c, { 0xB3, 7, 64 });
    send (c, { 0xB3, 120, 0 });
    send (c, { 0x93, 61, 127 });
    CHECK (level (c, 0.2) - piano < -12 - 9); // volume 64: -12 dB more

    SECTION ("GM System On: the first program, volume 100")
    {
        send (c, { 0xF0, 0x7E, 0x7F, 0x09, 0x01, 0xF7 });
        send (c, { 0xB3, 120, 0 });
        send (c, { 0x93, 60, 127 });
        CHECK (level (c) - piano == Catch::Approx (-4.15).margin (0.3)); // 100 of 127, squared
    }
    SECTION ("drums on channel 10, with its own setup's levels")
    {
        ts::Channel d (library, pool);
        d.prepare (kRate, 512);
        send (d, { 0xB9, 7, 127 });
        send (d, { 0xB9, 120, 0 });
        send (d, { 0x99, 38, 127 });
        const double full = level (d);
        CHECK (full - piano == Catch::Approx (-24).margin (0.5));
        send (d, { 0xF0, 0x43, 0x10, 0x4C, 0x30, 38, 0x02, 64, 0xF7 }); // setup 0 is channel 10's
        send (d, { 0xF0, 0x43, 0x10, 0x4C, 0x31, 38, 0x02, 10, 0xF7 }); // setup 1 is channel 9's: not this one
        send (d, { 0xB9, 120, 0 });
        send (d, { 0x99, 38, 127 });
        CHECK (level (d) - full == Catch::Approx (-11.9).margin (0.3));
        send (d, { 0xC9, 0 }); // the same kit again (a host before Play): the levels stay
        send (d, { 0xB9, 120, 0 });
        send (d, { 0x99, 38, 127 });
        CHECK (level (d) - full == Catch::Approx (-11.9).margin (0.3));
        send (d, { 0xC9, 5 }); // another kit: its setup starts afresh, as on the keyboard
        send (d, { 0xB9, 120, 0 });
        send (d, { 0x99, 38, 127 });
        CHECK (level (d) - full == Catch::Approx (0).margin (0.3));
        send (d, { 0xF0, 0x43, 0x10, 0x4C, 0x30, 38, 0x02, 64, 0xF7 }); // the style's levels after its program
        send (d, { 0xB9, 120, 0 });
        send (d, { 0x99, 38, 127 });
        CHECK (level (d) - full == Catch::Approx (-11.9).margin (0.3));
        send (d, { 0xF0, 0x43, 0x10, 0x4C, 0x00, 0x00, 0x7D, 0x00, 0xF7 }); // XG drum setup reset, setup 0: the kit as it is
        send (d, { 0xB9, 120, 0 });
        send (d, { 0x99, 38, 127 });
        CHECK (level (d) - full == Catch::Approx (0).margin (0.3));
    }
}

TEST_CASE ("The plug-in offline: a program and a note at the same moment, the note sounds", "[channel]")
{
    PluginProcessor p;
    p.setNonRealtime (true);
    p.prepareToPlay (kRate, 512);
    juce::AudioBuffer<float> b (2, 512);
    juce::MidiBuffer m;
    m.addEvent (juce::MidiMessage::controllerEvent (1, 7, 127), 0);
    m.addEvent (juce::MidiMessage::programChange (1, 5), 0);
    m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 127), 0);
    p.processBlock (b, m);
    // with no library on the machine it stays silent but does not fail; with one, it sounds
    if (!p.channel().instrument().empty())
        CHECK (b.getMagnitude (0, 512) > 0.01f);
}

TEST_CASE ("A note waits for its instrument: until the one wanted is read, nothing else plays it", "[channel]")
{
    // the user heard "a piano sound" for a drum kit's first bars: the instrument from before played its notes while the kit was read
    Shelf shelf ("melodic * * 0 piano.sfz\nmelodic * * 33 bass.sfz\n", { { "piano.sfz", 0 }, { "bass.sfz", -12 } });
    ts::Library library;
    library.add (shelf.path ("map.tsv").toStdString());
    ts::SamplePool pool { ts::makeFileReader() };
    ts::Channel c (library, pool);
    c.prepare (kRate, 512);
    send (c, { 0x90, 60, 127 });
    CHECK (level (c) > -10); // the piano, read
    const uint8_t program[] { 0xC0, 33 }, note[] { 0x90, 62, 127 }, off[] { 0x90, 60, 0 }, sound[] { 0xB0, 120, 0 };
    c.midi (off, 2);
    c.midi (sound, 3);
    c.midi (program, 2); // the bass, not read yet
    c.midi (note, 3);
    CHECK (level (c) < -100);
    while (c.pending())
        c.load();
    c.midi (note, 3);
    CHECK (level (c) > -25); // read: it plays
}

TEST_CASE ("A fresh channel reads nothing until a sound is asked for", "[channel]")
{
    // JamKomp's three instances each read a piano nobody played, 3.7 s at 48 kHz (2026-12-20)
    Shelf shelf ("melodic * * 0 piano.sfz\nmelodic * * 33 bass.sfz\n", { { "piano.sfz", 0 }, { "bass.sfz", -12 } });
    ts::Library library;
    library.add (shelf.path ("map.tsv").toStdString());
    ts::SamplePool pool { ts::makeFileReader() };
    ts::Channel c (library, pool);
    c.prepare (kRate, 512);
    CHECK (c.asleep());
    CHECK (!c.pending()); // no piano read
    const uint8_t cc[] { 0xB0, 7, 100 }, program[] { 0xC0, 33 };
    c.midi (cc, 3);
    CHECK (!c.pending()); // a controller asks for nothing
    c.midi (program, 2);
    CHECK (c.pending()); // a program does
    CHECK (c.address().program == 33);
    ts::Channel d (library, pool);
    d.prepare (kRate, 512);
    const uint8_t note[] { 0x90, 60, 100 };
    d.midi (note, 3); // a first note asks for the bank and program it has (live it waits for it)
    CHECK (d.pending());
    while (d.pending())
        d.load();
    d.midi (note, 3);
    CHECK (level (d) > -20); // the piano, read (volume 100, velocity 100)
}

TEST_CASE ("An instrument read before the host's prepare plays at the host's rate", "[channel]")
{
    // a project's voice is read in setStateInformation, before prepareToPlay: it kept the rate it was read at (2026-12-20)
    Shelf shelf ("melodic * * 33 bass.sfz\n", { { "bass.sfz", -12 } });
    ts::Library library;
    library.add (shelf.path ("map.tsv").toStdString());
    ts::SamplePool pool { ts::makeFileReader() };
    const uint8_t program[] { 0xC0, 33 }, note[] { 0x90, 45, 127 };
    const auto play = [&] (ts::Channel& c) {
        std::vector<float> l (4096), r (4096);
        c.midi (note, 3);
        c.render (l.data(), r.data(), 4096);
        return l;
    };
    ts::Channel early (library, pool), late (library, pool);
    early.prepare (48000, 512); // read at the plug-in's start values, then the host's rate
    early.midi (program, 2);
    while (early.pending())
        early.load();
    early.prepare (44100, 512);
    late.prepare (44100, 512); // the host's rate first
    late.midi (program, 2);
    while (late.pending())
        late.load();
    const auto a = play (early), b = play (late);
    double diff = 0, sum = 0;
    for (size_t k = 0; k < a.size(); ++k)
        diff += std::abs (a[k] - b[k]), sum += std::abs (b[k]);
    CHECK (sum > 1);
    CHECK (diff < 1e-3 * sum);
}

TEST_CASE ("The plug-in: a GM System On at the same moment as the bank and program goes first, and keeps them", "[channel]")
{
    // a song's two tracks at tick 0: the bank and program on one, GM System On on the other, after them (JJazzLab, 2026-12-18)
    for (const bool offline : { false, true })
    {
        PluginProcessor p;
        p.setNonRealtime (offline);
        p.prepareToPlay (kRate, 512);
        juce::AudioBuffer<float> b (2, 512);
        juce::MidiBuffer m;
        m.addEvent (juce::MidiMessage::controllerEvent (10, 0, 127), 0);
        m.addEvent (juce::MidiMessage::controllerEvent (10, 32, 8), 0);
        m.addEvent (juce::MidiMessage::programChange (10, 73), 0);
        const uint8_t gm[] { 0xF0, 0x7E, 0x7F, 0x09, 0x01, 0xF7 };
        m.addEvent (gm, 6, 0);
        p.processBlock (b, m);
        const auto a = p.channel().address();
        CHECK (a.msb == 127);
        CHECK (a.lsb == 8);
        CHECK (a.program == 73);
    }
}

TEST_CASE ("Sixteen parts: each channel its own instrument; SysEx to all; level, pan, mute, solo and an output of its own", "[multi]")
{
    Shelf shelf ("melodic * * 0 piano.sfz\nmelodic * * 33 bass.sfz\ndrums * * * kit.sfz\n", { { "piano.sfz", 0 }, { "bass.sfz", -12 }, { "kit.sfz", -24 } });
    ts::Library library;
    library.add (shelf.path ("map.tsv").toStdString());
    ts::SamplePool pool { ts::makeFileReader() };
    ts::Multi m (library, pool);
    m.prepare (kRate, 512);
    const auto settle = [&] {
        while (m.pending())
        {
            m.load();
            float l[1] {}, r[1] {};
            m.render (l, r, nullptr, 0);
        }
    };
    const auto play = [&] (std::initializer_list<std::vector<uint8_t>> messages, float* const* outs = nullptr) {
        for (const auto& b : messages) // as offline: a note asks for its part's sound before it is played
            if (b.size() >= 3 && (b[0] & 0xF0) == 0x90 && b[2] > 0)
                m.part (b[0] & 0x0F).wake();
        settle();
        for (const auto& b : messages)
            m.midi (b.data(), b.size());
        std::vector<float> l (size_t (0.1 * kRate)), r (l.size());
        for (size_t at = 0; at < l.size(); at += 512)
            m.render (l.data() + at, r.data() + at, outs, int (std::min<size_t> (512, l.size() - at)));
        for (int c = 0; c < 16; ++c) // quiet again for the next
        {
            const uint8_t off[] { uint8_t (0xB0 | c), 120, 0 };
            m.midi (off, 3);
        }
        return std::pair { db (rms (l, 0.05)), db (rms (r, 0.05)) };
    };
    settle();
    CHECK (m.part (9).drums());   // channel 10: a kit from the start
    CHECK (!m.part (0).drums());
    for (int c = 0; c < 16; ++c)
    {
        const uint8_t full[] { uint8_t (0xB0 | c), 7, 127 };
        m.midi (full, 3);
    }
    const double piano = play ({ { 0x90, 60, 127 } }).first;
    CHECK (piano > -10);
    CHECK (play ({ { 0x99, 38, 127 } }).first - piano == Catch::Approx (-24).margin (0.5)); // channel 10: the kit
    m.midi (std::array<uint8_t, 2> { 0xC3, 33 }.data(), 2); // channel 4 the bass; channel 1 stays the piano
    CHECK (play ({ { 0x93, 60, 127 } }).first - piano == Catch::Approx (-12).margin (0.5));
    CHECK (play ({ { 0x90, 60, 127 } }).first - piano == Catch::Approx (0).margin (0.5));

    SECTION ("a SysEx goes to every part: GM System On puts each back on its default")
    {
        m.midi (std::array<uint8_t, 6> { 0xF0, 0x7E, 0x7F, 0x09, 0x01, 0xF7 }.data(), 6);
        settle();
        CHECK (m.part (3).address().program == 0);
        CHECK (m.part (9).drums());
    }
    SECTION ("level, pan, mute and solo")
    {
        m.mix (0).gain = 0.5f;
        CHECK (play ({ { 0x90, 60, 127 } }).first - piano == Catch::Approx (-6.02).margin (0.1));
        m.mix (0).gain = 1.0f;
        m.mix (0).pan = 1.0f; // right: the left side goes
        const auto [l, r] = play ({ { 0x90, 60, 127 } });
        CHECK (l < -100);
        CHECK (r - piano == Catch::Approx (0).margin (0.5));
        m.mix (0).pan = 0.0f;
        m.mix (0).mute = true;
        CHECK (play ({ { 0x90, 60, 127 } }).first < -100);
        m.mix (0).mute = false;
        m.mix (3).solo = true; // a solo elsewhere: channel 1 goes quiet, channel 4 plays
        CHECK (play ({ { 0x90, 60, 127 } }).first < -100);
        CHECK (play ({ { 0x93, 60, 127 } }).first - piano == Catch::Approx (-12).margin (0.5));
    }
    SECTION ("an output of its own: not in the mix")
    {
        std::vector<float> ownL (size_t (0.1 * kRate)), ownR (ownL.size());
        std::array<float*, 32> outs {};
        outs[2 * 0] = ownL.data(), outs[2 * 0 + 1] = ownR.data();
        // the helper renders in blocks of 512 from the start of the buffers it is given: one block is enough for this check
        settle();
        m.midi (std::array<uint8_t, 3> { 0x90, 60, 127 }.data(), 3);
        std::vector<float> l (512), r (512);
        m.render (l.data(), r.data(), outs.data(), 512);
        CHECK (db (rms (l)) < -100);
        CHECK (db (rms (std::vector<float> (ownL.begin(), ownL.begin() + 512))) > -20);
    }
}

TEST_CASE ("The plug-in with sixteen parts: every channel plays, a part can have its own output, a project keeps the instruments", "[multi]")
{
    // with no library on the machine it stays silent but does not fail; the checks of sound need one
    const auto sixteen = [] (PluginProcessor& p) { p.state.getParameter ("parts")->setValueNotifyingHost (1.0f); };
    PluginProcessor p;
    sixteen (p);
    p.setNonRealtime (true);
    p.enableAllBuses();
    p.prepareToPlay (kRate, 512);
    REQUIRE (p.getTotalNumOutputChannels() == 2 + 2 * 16);
    juce::AudioBuffer<float> b (p.getTotalNumOutputChannels(), 512);
    juce::MidiBuffer m;
    m.addEvent (juce::MidiMessage::programChange (4, 33), 0);
    m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 127), 0);
    m.addEvent (juce::MidiMessage::noteOn (4, 40, (juce::uint8) 127), 0);
    m.addEvent (juce::MidiMessage::noteOn (10, 38, (juce::uint8) 127), 0);
    p.processBlock (b, m);
    REQUIRE (p.multiReady());
    CHECK (p.multi().part (3).address().program == 33);
    CHECK (p.multi().part (9).drums());
    const bool library = !p.multi().part (0).instrument().empty();
    if (library)
    {
        // every bus is on: each part sounds on its own output, and nothing in the mix
        CHECK (b.getMagnitude (0, 0, 512) == 0.0f);
        for (const int c : { 0, 3, 9 })
            CHECK (b.getMagnitude (2 + 2 * c, 0, 512) > 0.001f);
        CHECK (b.getMagnitude (2 + 2 * 1, 0, 512) == 0.0f);
    }
    juce::MemoryBlock saved;
    p.getStateInformation (saved);

    PluginProcessor q; // a project opened again: its parts come back, and with the buses off all goes into the mix
    q.setNonRealtime (true);
    q.setStateInformation (saved.getData(), int (saved.getSize()));
    q.prepareToPlay (kRate, 512);
    juce::AudioBuffer<float> c (q.getTotalNumOutputChannels(), 512);
    juce::MidiBuffer n;
    n.addEvent (juce::MidiMessage::noteOn (4, 40, (juce::uint8) 127), 0);
    q.processBlock (c, n);
    REQUIRE (q.multiReady());
    CHECK (q.multi().part (3).address().program == 33);
    if (library)
        CHECK (c.getMagnitude (0, 0, 512) > 0.001f);
}

TEST_CASE ("The plug-in with sixteen parts: a part's level, pan, mute and solo", "[multi]")
{
    PluginProcessor p;
    p.state.getParameter ("parts")->setValueNotifyingHost (1.0f);
    p.setNonRealtime (true);
    p.prepareToPlay (kRate, 512);
    const auto play = [&] {
        juce::AudioBuffer<float> b (2, 4096);
        juce::MidiBuffer m;
        m.addEvent (juce::MidiMessage::controllerEvent (1, 120, 0), 0);
        m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 127), 0);
        juce::AudioBuffer<float> block (2, 512);
        for (int at = 0; at < 4096; at += 512)
        {
            block.clear();
            p.processBlock (block, m);
            m.clear();
            for (int k = 0; k < 2; ++k)
                b.copyFrom (k, at, block, k, 0, 512);
        }
        return std::pair { b.getRMSLevel (0, 1024, 3072), b.getRMSLevel (1, 1024, 3072) };
    };
    const auto set = [&] (const char* id, float v) { p.state.getParameter (id)->setValueNotifyingHost (p.state.getParameter (id)->convertTo0to1 (v)); };
    const auto [l0, r0] = play();
    if (p.multi().part (0).instrument().empty())
        return; // no library on this machine
    set ("p1_level", -6.0f);
    CHECK (db (play().first / l0) == Catch::Approx (-6).margin (0.2));
    set ("p1_level", 0.0f);
    set ("p1_pan", 100.0f);
    const auto [l1, r1] = play();
    CHECK (l1 < 1e-6f);
    CHECK (db (r1 / r0) == Catch::Approx (0).margin (0.5));
    set ("p1_pan", 0.0f);
    set ("p1_mute", 1.0f);
    CHECK (play().first < 1e-6f);
    set ("p1_mute", 0.0f);
    set ("p2_solo", 1.0f);
    CHECK (play().first < 1e-6f);
}

TEST_CASE ("snapshot: the panel to a PNG (TOMMYROMPLER_SNAPSHOT)", "[.snapshot]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor p;
    p.state.getParameter ("parts")->setValueNotifyingHost (1.0f);
    p.setNonRealtime (true);
    p.prepareToPlay (kRate, 512);
    juce::AudioBuffer<float> b (2, 512);
    juce::MidiBuffer m;
    m.addEvent (juce::MidiMessage::programChange (2, 33), 0);
    m.addEvent (juce::MidiMessage::programChange (3, 48), 0);
    m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 127), 0);
    m.addEvent (juce::MidiMessage::noteOn (10, 38, (juce::uint8) 127), 0);
    p.processBlock (b, m);
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    for (int i = 0; i < 3; ++i)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil (120);
        juce::MidiBuffer none;
        p.processBlock (b, none);
    }
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds());
    const juce::File out (juce::SystemStats::getEnvironmentVariable ("TOMMYROMPLER_SNAPSHOT", "panel.png"));
    out.deleteFile();
    juce::FileOutputStream stream (out);
    juce::PNGImageFormat().writeImageToStream (image, stream);
    stream.flush();

    // the browser, for channel 10 (a kit)
    dynamic_cast<PluginEditor&> (*editor).browse (9);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (120);
    const auto browser = editor->createComponentSnapshot (editor->getLocalBounds());
    const auto second = out.getSiblingFile (out.getFileNameWithoutExtension() + "-browser.png");
    second.deleteFile();
    juce::FileOutputStream again (second);
    juce::PNGImageFormat().writeImageToStream (browser, again);
}

// an SFZ or a whole GM/XG song and a MIDI file to a WAV: build/rompler.exe (tools/Render.cpp)

TEST_CASE ("probe: kits", "[.probe]")
{
    const juce::File folder (juce::SystemStats::getEnvironmentVariable ("KITS", {}));
    for (const auto& d : folder.findChildFiles (juce::File::findDirectories, false))
    {
        const auto i = ts::readSfz (d.getChildFile (d.getFileName() + ".sfz").getFullPathName().toStdString());
        std::string unknown;
        for (const auto& u : i.unknown)
            unknown += u + " ";
        WARN (d.getFileName() << ": " << i.regions.size() << " regions, " << i.errors.size() << " errors, unknown: " << unknown);
    }
}

TEST_CASE ("A sample path is tidied: doubled slashes, . and .. go", "[sfz]")
{
    const auto i = ts::parseSfz ("<control> default_path=..\\kits\\ <region> sample=./a/../b.wav", "D:/x/y/");
    REQUIRE (i.regions.size() == 1);
    CHECK (i.regions[0].sample == "D:/x/kits/b.wav");
}

TEST_CASE ("A channel given its mode before it is prepared still starts at volume 100", "[channel]")
{
    Shelf shelf ("melodic * * * piano.sfz\n", { { "piano.sfz", 0 } });
    ts::Library library;
    library.add (shelf.path ("map.tsv").toStdString());
    ts::SamplePool pool { ts::makeFileReader() };
    ts::Channel c (library, pool);
    c.setMode (ts::Channel::Mode::Melodic); // as rompler render does
    c.prepare (kRate, 512);
    send (c, { 0x90, 57, 100 });
    CHECK (level (c) > -20);
}

TEST_CASE ("XG part mode makes a channel drums, with the setup it names", "[channel]")
{
    Shelf shelf ("melodic * * * piano.sfz\ndrums * * * kit.sfz\n", { { "piano.sfz", 0 }, { "kit.sfz", -6 } });
    ts::Library library;
    library.add (shelf.path ("map.tsv").toStdString());
    ts::SamplePool pool { ts::makeFileReader() };
    ts::Channel c (library, pool);
    c.prepare (kRate, 512);
    send (c, { 0xF0, 0x43, 0x10, 0x4C, 0x08, 0x00, 0x07, 0x02, 0xF7 }); // part 1: drum setup 1
    send (c, { 0xF0, 0x43, 0x10, 0x4C, 0x30, 38, 0x02, 64, 0xF7 });   // setup 1 (30), key 38: 64
    send (c, { 0xB0, 7, 127 });
    send (c, { 0x90, 38, 127 });
    CHECK (c.drums());
    CHECK (level (c) == Catch::Approx (-6 - 11.9 - 3.0).margin (0.6)); // the kit, the key's level; a sine's RMS is 3 dB under its peak
}

TEST_CASE ("A drum setup's pitch and pan for a key, and back to the kit as it is", "[channel]")
{
    Shelf shelf ("drums * * * kit.sfz\n", { { "kit.sfz", 0 } });
    ts::Library library;
    library.add (shelf.path ("map.tsv").toStdString());
    ts::SamplePool pool { ts::makeFileReader() };
    ts::Channel c (library, pool);
    c.prepare (kRate, 512);
    auto play = [&] {
        send (c, { 0xB9, 120, 0 });
        send (c, { 0x99, 60, 127 });
        std::vector<float> l (size_t (0.5 * kRate)), r (l.size());
        for (size_t at = 0; at < l.size(); at += 512)
            c.render (l.data() + at, r.data() + at, int (std::min<size_t> (512, l.size() - at)));
        return std::tuple { frequency (l, 0.1, 0.5), db (rms (l, 0.1)), db (rms (r, 0.1)) };
    };
    send (c, { 0xB9, 7, 127 });
    const auto [f0, l0, r0] = play();
    CHECK (std::abs (f0 - 100) < 1.5);
    CHECK (std::abs (l0 - r0) < 0.1);
    send (c, { 0xF0, 0x43, 0x10, 0x4C, 0x30, 60, 0x00, 64 + 7, 0xF7 }); // coarse: up a fifth
    send (c, { 0xF0, 0x43, 0x10, 0x4C, 0x30, 60, 0x04, 1, 0xF7 });      // pan: hard left
    const auto [f1, l1, r1] = play();
    CHECK (std::abs (f1 - 100 * std::pow (2.0, 7 / 12.0)) < 1.5);
    CHECK (r1 < -80);
    send (c, { 0xF0, 0x43, 0x10, 0x4C, 0x30, 60, 0x01, 64 + 50, 0xF7 }); // fine: 50 cents more
    CHECK (std::abs (std::get<0> (play()) - 100 * std::pow (2.0, 7.5 / 12.0)) < 1.5);
    send (c, { 0xF0, 0x43, 0x10, 0x4C, 0x00, 0x00, 0x7D, 0x00, 0xF7 }); // the kit as it is
    const auto [f2, l2, r2] = play();
    CHECK (std::abs (f2 - 100) < 1.5);
    CHECK (std::abs (l2 - r2) < 0.1);
}

TEST_CASE ("An unlooped sample at another rate is made at the output's rate: a tone keeps its pitch, closely", "[sfz]")
{
    // 19 kHz recorded at 48 kHz, played at 44.1 kHz: the long sinc keeps it within a hair of a pure tone
    juce::TemporaryFile wav (".wav");
    {
        juce::AudioBuffer<float> b (1, 48000);
        for (int i = 0; i < 48000; ++i)
            b.setSample (0, i, 0.5f * float (std::sin (2 * 3.14159265358979 * 19000.0 * i / 48000.0)));
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (wav.getFile());
        juce::WavAudioFormat f;
        auto w = f.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (48000).withNumChannels (1).withBitsPerSample (24));
        REQUIRE (w != nullptr);
        w->writeFromAudioSampleBuffer (b, 0, 48000);
    }
    ts::SamplePool pool { ts::makeFileReader() };
    ts::Player p;
    const auto mode = GENERATE (std::string (""), std::string (" loop_mode=one_shot"));
    p.load (ts::parseSfz ("<region> sample=" + wav.getFile().getFullPathName().replaceCharacter ('\\', '/').toStdString() + " pitch_keycenter=60 ampeg_release=0.01" + mode, ""), pool);
    p.prepare (44100, 512);
    p.controller (7, 127);
    p.noteOn (60, 127);
    std::vector<float> l (44100), r (44100);
    for (int at = 0; at < 44100; at += 512)
        p.render (l.data() + at, r.data() + at, std::min (512, 44100 - at));
    // the best fitting 19 kHz sine over 0.1 to 0.9 s, and what is left
    double sc = 0, ss = 0, cc = 0, cs = 0, xs = 0, xc = 0;
    for (int i = 4410; i < 39690; ++i)
    {
        const double ph = 2 * 3.14159265358979 * 19000.0 * i / 44100.0, s = std::sin (ph), c = std::cos (ph);
        ss += s * s, cc += c * c, cs += c * s, xs += l[size_t (i)] * s, xc += l[size_t (i)] * c;
    }
    const double det = ss * cc - cs * cs, a = (xs * cc - xc * cs) / det, b = (xc * ss - xs * cs) / det;
    double worst = 0;
    for (int i = 4410; i < 39690; ++i)
    {
        const double ph = 2 * 3.14159265358979 * 19000.0 * i / 44100.0;
        worst = std::max (worst, std::abs (l[size_t (i)] - (a * std::sin (ph) + b * std::cos (ph))));
    }
    (void) sc;
    CHECK (std::hypot (a, b) == Catch::Approx (0.5).margin (0.01)); // in the middle, each side at full level
    CHECK (worst < 0.0004);
}

// how long reading an instrument takes, step by step, twice in one process (the second time its samples are in the pool):
// LOADTIME="msb/lsb/program[d] ..." (d: a kit), the library as the plug-in finds it
TEST_CASE ("probe: load time", "[.loadtime]")
{
    ts::Library library;
    rompler::addAll (library, rompler::libraryPaths());
    auto& pool = rompler::sharedPool();
    using clock = std::chrono::steady_clock;
    auto ms = [] (clock::time_point a, clock::time_point b) { return std::chrono::duration<double, std::milli> (b - a).count(); };
    for (int round = 1; round <= 2; ++round)
        for (const auto& word : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("LOADTIME", {}), " ", ""))
        {
            const bool drums = word.endsWithChar ('d');
            const auto p = juce::StringArray::fromTokens (word.trimCharactersAtEnd ("d"), "/", "");
            const ts::Address a { p[0].getIntValue(), p[1].getIntValue(), p[2].getIntValue() };
            const auto t0 = clock::now();
            auto path = library.find (a, drums);
            if (ts::isSf2 (path))
                path = ts::sf2Preset (path, a.msb, a.program, drums);
            const auto t1 = clock::now();
            const auto instrument = ts::isSf2 (path) ? ts::readSf2 (path) : ts::readSfz (path);
            const auto t2 = clock::now();
            ts::Player player;
            player.load (instrument, pool);
            const auto t3 = clock::now();
            player.prepare (juce::SystemStats::getEnvironmentVariable ("LOADRATE", "48000").getDoubleValue(), 512);
            const auto t4 = clock::now();
            WARN ("round " << round << " " << word << " " << path << ": find " << ms (t0, t1) << " ms, parse " << ms (t1, t2) << " ms ("
                           << instrument.regions.size() << " regions), samples " << ms (t2, t3) << " ms, prepare " << ms (t3, t4) << " ms; pool "
                           << pool.bytes() / 1048576 << " MB");
        }
}

TEST_CASE ("The sample pool keeps what is in use, and lets the longest unused go first down to a size", "[sfz]")
{
    ts::SamplePool pool { ts::makeFileReader() };
    std::string error;
    auto sine = pool.get ("*sine", error), noise = pool.get ("*noise", error), silence = pool.get ("*silence", error);
    const size_t noiseBytes = (noise->data[0].size() + noise->data[1].size()) * sizeof (int16_t);
    pool.get ("*sine", error); // asked for again: now the newest
    sine.reset();
    noise.reset();              // sine and noise unused; silence in use
    const size_t silenceBytes = (silence->data[0].size() + silence->data[1].size()) * sizeof (int16_t);
    pool.trim (noiseBytes / 2);  // less room than the noise: the one asked for longest ago goes (noise), and then it fits: sine stays
    CHECK (pool.bytes() < noiseBytes);
    CHECK (pool.bytes() > silenceBytes); // the sine is still there
    pool.trim (0);               // all that is unused goes; silence is in use and stays
    CHECK (pool.bytes() == silenceBytes);
}

TEST_CASE ("SFZ: x_interval, x_lointerval and x_hiinterval say which interval from the previous key a region is for", "[sfz]")
{
    const auto i = ts::parseSfz ("<region> sample=*sine key=60 "
                                 "<region> sample=*sine key=60 trigger=legato x_interval=-3 "
                                 "<group> trigger=legato x_lointerval=1 <region> sample=*sine key=60 x_hiinterval=12 "
                                 "<group> <region> sample=*sine key=61", {});
    REQUIRE (i.regions.size() == 4);
    CHECK (!i.regions[0].byInterval);
    CHECK (i.regions[1].byInterval);
    CHECK (i.regions[1].loInterval == -3);
    CHECK (i.regions[1].hiInterval == -3);
    CHECK (i.regions[2].byInterval);
    CHECK (i.regions[2].loInterval == 1);
    CHECK (i.regions[2].hiInterval == 12);
    CHECK (!i.regions[3].byInterval); // a new <group> starts over
    CHECK (i.unknown.empty());
}

namespace
{
// the ordinary note is 20 dB down; the transition a fourth up is at full level; every other bound note is the ordinary one again
const std::string kTransitions = "<global> ampeg_release=0.01 "
                                 "<region> sample=*sine trigger=first volume=-20 "
                                 "<region> sample=*sine trigger=legato x_interval=5 "
                                 "<region> sample=*sine trigger=legato x_lointerval=-127 x_hiinterval=4 volume=-20 "
                                 "<region> sample=*sine trigger=legato x_lointerval=6 x_hiinterval=127 volume=-20 ";
} // namespace

TEST_CASE ("A recorded transition is chosen by the interval from the key still down, and takes that key's sound over")
{
    Rig rig (kTransitions + "<region> sample=*noise trigger=release volume=-20 ampeg_release=0.05");
    REQUIRE (rig.errors.empty());
    rig.player.noteOn (60, 127);
    const double plain = db (rms (rig.run (0.3).l, 0.1));
    CHECK (rig.player.voicesSounding() == 1);

    rig.player.noteOn (65, 127); // a fourth up while 60 is down: the transition
    auto o = rig.run (0.3);
    CHECK (rig.player.voicesSounding() == 1);                                            // 60 has ended, though its key is still down
    CHECK (std::abs (db (rms (o.l, 0.1)) - (plain + 20)) < 0.5);                         // the loud region
    CHECK (std::abs (frequency (o.l, 0.1, 0.3) - 100 * std::pow (2.0, 5 / 12.0)) < 3.0); // and only the new pitch
    rig.player.noteOff (60); // the key that was taken over: its end was in the transition, so no release sample
    CHECK (rig.player.voicesSounding() == 1);

    rig.player.noteOn (67, 127); // two semitones up from 65: no transition for that, the ordinary note, and 65 ends too
    o = rig.run (0.3);
    CHECK (rig.player.voicesSounding() == 1);
    CHECK (std::abs (db (rms (o.l, 0.1)) - plain) < 0.5);
    CHECK (std::abs (frequency (o.l, 0.1, 0.3) - 100 * std::pow (2.0, 7 / 12.0)) < 3.0);
    rig.player.noteOff (65);
    CHECK (rig.player.voicesSounding() == 1);
    rig.player.noteOff (67); // the note that sounds: its release sample plays
    CHECK (rig.player.voicesSounding() == 2);
    rig.player.controller (120, 0); // the made noise has no end of its own, as a recorded release sample has
    rig.run (0.1);
    CHECK (rig.player.voicesSounding() == 0);

    rig.player.noteOn (65, 127); // after a rest: a first note, never a transition
    CHECK (std::abs (db (rms (rig.run (0.3).l, 0.1)) - plain) < 0.5);
}

TEST_CASE ("The previous key is the one pressed last; keys together are a chord; the same key again is interval 0")
{
    Rig rig (kTransitions);
    rig.player.noteOn (60, 127);
    const double plain = db (rms (rig.run (0.3).l, 0.1));
    rig.player.noteOn (62, 127); // +2: the ordinary note again
    rig.run (0.1);
    rig.player.noteOn (67, 127); // +5 from 62 (the transition), not +7 from 60
    auto o = rig.run (0.3);
    CHECK (rig.player.voicesSounding() == 1);
    CHECK (std::abs (db (rms (o.l, 0.1)) - (plain + 20)) < 0.5);

    rig.player.noteOn (67, 127); // struck again while it is down: interval 0, the ordinary note, and the old one ends
    o = rig.run (0.3);
    CHECK (rig.player.voicesSounding() == 1);
    CHECK (std::abs (db (rms (o.l, 0.1)) - plain) < 0.5);
    rig.player.noteOff (67);
    rig.run (0.2);
    CHECK (rig.player.voicesSounding() == 0); // its note-off ends it: the key is not marked as taken over by itself
}

TEST_CASE ("Keys struck together are a chord: all sound, none is a transition from another")
{
    Rig rig (kTransitions);
    rig.player.noteOn (60, 127);
    rig.run (0.01);
    rig.player.noteOn (65, 127); // a fourth up, 10 ms later
    rig.run (0.01);
    rig.player.noteOn (70, 127);
    rig.run (0.1);
    CHECK (rig.player.voicesSounding() == 3);
}

TEST_CASE ("Without an interval nothing changes: a legato region plays over the note before it")
{
    Rig rig ("<global> ampeg_release=0.01 <region> sample=*sine trigger=first <region> sample=*sine trigger=legato");
    rig.player.noteOn (60, 127);
    rig.run (0.1);
    rig.player.noteOn (64, 127);
    rig.run (0.1);
    CHECK (rig.player.voicesSounding() == 2);
}

TEST_CASE ("A note let go keeps its bend; one the pedal holds follows the wheel until the pedal is up")
{
    const double down = 100 * std::pow (2.0, -2 / 12.0); // two semitones under the sine's 100 Hz
    Rig rig ("<region> sample=*sine pitch_keycenter=60 ampeg_release=4");
    rig.player.noteOn (60, 127);
    rig.player.pitchBend (0);
    rig.run (0.2);
    rig.player.noteOff (60);
    rig.player.pitchBend (8192);
    auto o = rig.run (0.5);
    CHECK (std::abs (frequency (o.l, 0.05, 0.45) - down) < 1.5); // the tail stays where it was let go
    rig.player.controller (120, 0);
    rig.player.noteOn (60, 127);
    o = rig.run (0.5);
    CHECK (std::abs (frequency (o.l, 0.05, 0.45) - 100) < 1.5); // a new note is at its own pitch

    rig.player.controller (64, 127);
    rig.player.noteOff (60);
    rig.player.pitchBend (0);
    o = rig.run (0.5);
    CHECK (std::abs (frequency (o.l, 0.05, 0.45) - down) < 1.5); // held by the pedal: it follows
    rig.player.controller (64, 0);
    rig.player.pitchBend (8192);
    o = rig.run (0.5);
    CHECK (std::abs (frequency (o.l, 0.05, 0.45) - down) < 1.5); // the pedal is up: it stays
}

TEST_CASE ("A release sample and a one-shot keep the bend of the moment their key went up")
{
    // a second of 100 Hz in a file: the made sine is one period, over at once when it is not looped
    juce::TemporaryFile wav (".wav");
    {
        juce::AudioBuffer<float> b (1, 48000);
        for (int i = 0; i < 48000; ++i)
            b.setSample (0, i, 0.5f * float (std::sin (2 * 3.14159265358979 * 100.0 * i / 48000.0)));
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (wav.getFile());
        juce::WavAudioFormat f;
        auto w = f.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (48000).withNumChannels (1).withBitsPerSample (24));
        REQUIRE (w != nullptr);
        w->writeFromAudioSampleBuffer (b, 0, 48000);
    }
    const auto region = "<region> sample=" + wav.getFile().getFullPathName().replaceCharacter ('\\', '/').toStdString() + " pitch_keycenter=60";
    const double down = 100 * std::pow (2.0, -2 / 12.0);
    for (const std::string how : { " trigger=release", " loop_mode=one_shot" })
    {
        Rig rig (region + how);
        REQUIRE (rig.errors.empty());
        rig.player.noteOn (60, 127);
        rig.player.pitchBend (0);
        rig.run (0.1);
        rig.player.noteOff (60);
        rig.player.pitchBend (8192);
        auto o = rig.run (0.5);
        CHECK (std::abs (frequency (o.l, 0.05, 0.45) - down) < 1.5);
    }
}

TEST_CASE ("Width: the two sides differ and the mono sum stays")
{
    ts::Width w;
    w.set (0.9f, 0.0f);
    w.prepare (48000);
    std::vector<float> l (4800);
    for (size_t i = 0; i < l.size(); ++i)
        l[i] = std::sin (0.13f * float (i));
    std::vector<float> r = l;
    const auto in = l;
    w.process (l.data(), r.data(), int (l.size()));
    double side = 0, off = 0;
    for (size_t i = 0; i < l.size(); ++i)
    {
        side += (l[i] - r[i]) * (l[i] - r[i]);
        off = std::max (off, std::abs (double (l[i] + r[i]) / 2 - in[i]));
    }
    CHECK (side > 1.0);
    CHECK (off < 1e-5);
    const auto sfz = ts::parseSfz ("<control> x_width=0.45 x_dimension=1\n<control> default_path=a/\n<region> sample=b.wav", ".");
    CHECK (sfz.width == 0.45f);
    CHECK (sfz.dimension == 1.0f);
}
