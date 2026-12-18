// SPDX-License-Identifier: GPL-3.0-or-later
#include <PluginProcessor.h>
#include <Player.h>
#include <Sfz.h>

#include <juce_audio_formats/juce_audio_formats.h>
#include <catch2/catch_test_macros.hpp>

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

// an SFZ and a MIDI file to a WAV: SFZ, MIDI, OUT (24-bit), RATE (48000). Tests "[.file]"
TEST_CASE ("An SFZ plays a MIDI file", "[.file]")
{
    const auto env = [] (const char* name, const char* fallback = "") { return juce::SystemStats::getEnvironmentVariable (name, fallback); };
    const double rate = env ("RATE", "48000").getDoubleValue();
    PluginProcessor p;
    p.prepareToPlay (rate, 512);
    const auto errors = p.loadSfz (env ("SFZ"));
    for (const auto& e : errors)
        WARN (e);
    juce::MidiFile midi;
    juce::FileInputStream in (juce::File (env ("MIDI")));
    REQUIRE (in.openedOk());
    REQUIRE (midi.readFrom (in));
    midi.convertTimestampTicksToSeconds();
    juce::MidiMessageSequence all;
    for (int t = 0; t < midi.getNumTracks(); ++t)
        all.addSequence (*midi.getTrack (t), 0);
    all.sort();
    const double seconds = all.getEndTime() + env ("TAIL", "3").getDoubleValue();
    juce::AudioBuffer<float> out (2, int (seconds * rate));
    out.clear();
    int next = 0;
    for (int at = 0; at < out.getNumSamples(); at += 512)
    {
        const int n = std::min (512, out.getNumSamples() - at);
        juce::MidiBuffer events;
        while (next < all.getNumEvents() && all.getEventPointer (next)->message.getTimeStamp() * rate < at + n)
        {
            const auto& m = all.getEventPointer (next++)->message;
            events.addEvent (m, juce::jlimit (0, n - 1, int (m.getTimeStamp() * rate) - at));
        }
        juce::AudioBuffer<float> part (out.getArrayOfWritePointers(), 2, at, n);
        p.processBlock (part, events);
    }
    juce::File file (env ("OUT"));
    file.deleteFile();
    std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (file), rate, 2, 24, {}, 0));
    REQUIRE (w != nullptr);
    CHECK (w->writeFromAudioSampleBuffer (out, 0, out.getNumSamples()));
}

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
