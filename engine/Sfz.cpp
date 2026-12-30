// SPDX-License-Identifier: MIT
#include "Sfz.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <fstream>
#include <map>
#include <sstream>
#include <vector>

namespace ts
{
namespace
{
std::string slashes (std::string s)
{
    std::replace (s.begin(), s.end(), '\\', '/');
    return s;
}

/** Forward slashes, no doubled ones, no "." and "x/.." in it: a path the file reader takes as it is. */
std::string tidy (const std::string& path)
{
    const auto s = slashes (path);
    std::string head;
    size_t at = 0;
    if (s.size() > 1 && s[1] == ':')
        head = s.substr (0, 2), at = 2;
    if (at < s.size() && s[at] == '/')
        head += '/', ++at;
    std::vector<std::string> parts;
    while (at <= s.size())
    {
        const auto end = std::min (s.find ('/', at), s.size());
        const auto part = s.substr (at, end - at);
        if (part == "..")
        {
            if (!parts.empty() && parts.back() != "..")
                parts.pop_back();
            else if (head.empty())
                parts.push_back (part);
        }
        else if (!part.empty() && part != ".")
            parts.push_back (part);
        at = end + 1;
    }
    std::string out = head;
    for (size_t i = 0; i < parts.size(); ++i)
        out += (i ? "/" : "") + parts[i];
    return out;
}

std::string folderOf (const std::string& path)
{
    const auto at = slashes (path).find_last_of ('/');
    return at == std::string::npos ? std::string {} : path.substr (0, at + 1);
}

bool readFile (const std::string& path, std::string& out)
{
    std::ifstream in (path, std::ios::binary);
    if (!in)
        return false;
    std::ostringstream s;
    s << in.rdbuf();
    out = s.str();
    if (out.size() >= 3 && (unsigned char) out[0] == 0xef && (unsigned char) out[1] == 0xbb && (unsigned char) out[2] == 0xbf)
        out.erase (0, 3); // a UTF-8 mark
    return true;
}

std::string trim (const std::string& s)
{
    size_t a = 0, b = s.size();
    while (a < b && std::isspace ((unsigned char) s[a]))
        ++a;
    while (b > a && std::isspace ((unsigned char) s[b - 1]))
        --b;
    return s.substr (a, b - a);
}

std::string withoutComments (const std::string& text)
{
    std::string out;
    out.reserve (text.size());
    for (size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] == '/' && i + 1 < text.size() && text[i + 1] == '/')
        {
            while (i < text.size() && text[i] != '\n')
                ++i;
            out += '\n';
        }
        else if (text[i] == '/' && i + 1 < text.size() && text[i + 1] == '*')
        {
            i += 2;
            while (i + 1 < text.size() && !(text[i] == '*' && text[i + 1] == '/'))
                ++i;
            ++i;
            out += ' ';
        }
        else
            out += text[i];
    }
    return out;
}

/** #define and #include, line by line; defines are replaced in what follows them. */
std::string preprocess (const std::string& text, const std::string& folder, std::map<std::string, std::string>& defines, Instrument& result,
    int depth)
{
    std::string out;
    std::istringstream lines (withoutComments (text));
    std::string line;
    while (std::getline (lines, line))
    {
        auto trimmed = trim (line);
        if (trimmed.rfind ("#define", 0) == 0)
        {
            std::istringstream words (trimmed.substr (7));
            std::string name, value;
            words >> name;
            std::getline (words, value);
            if (!name.empty() && name[0] == '$')
                defines[name] = trim (value);
            continue;
        }
        // the longest names first, so $A does not eat $AB
        std::vector<std::string> names;
        for (const auto& d : defines)
            names.push_back (d.first);
        std::sort (names.begin(), names.end(), [] (const auto& a, const auto& b) { return a.size() > b.size(); });
        for (const auto& name : names)
            for (size_t at; (at = line.find (name)) != std::string::npos;)
                line.replace (at, name.size(), defines[name]);
        trimmed = trim (line);
        if (trimmed.rfind ("#include", 0) == 0)
        {
            const auto a = trimmed.find ('"'), b = trimmed.rfind ('"');
            if (a == std::string::npos || b <= a || depth > 16)
            {
                result.errors.push_back ("a bad #include: " + trimmed);
                continue;
            }
            const auto file = folder + slashes (trimmed.substr (a + 1, b - a - 1));
            std::string included;
            if (!readFile (file, included))
                result.errors.push_back ("#include: cannot read " + file);
            else
                out += preprocess (included, folder, defines, result, depth + 1) + "\n";
            continue;
        }
        out += line + "\n";
    }
    return out;
}

using Opcodes = std::vector<std::pair<std::string, std::string>>;

/** Splits the text into headers and opcodes. A value runs to the end of its line, to a '<', or to the next "name=". */
template <typename Header, typename Opcode>
void scan (const std::string& text, Header&& header, Opcode&& opcode)
{
    size_t i = 0;
    const size_t n = text.size();
    auto isName = [] (char c) { return std::isalnum ((unsigned char) c) || c == '_'; };
    while (i < n)
    {
        if (std::isspace ((unsigned char) text[i]))
        {
            ++i;
            continue;
        }
        if (text[i] == '<')
        {
            const auto close = text.find ('>', i);
            if (close == std::string::npos)
                return;
            header (text.substr (i + 1, close - i - 1));
            i = close + 1;
            continue;
        }
        size_t a = i;
        while (i < n && isName (text[i]))
            ++i;
        if (i == a || i >= n || text[i] != '=')
        {
            while (i < n && !std::isspace ((unsigned char) text[i]) && text[i] != '<')
                ++i; // not an opcode: skip the word
            continue;
        }
        const auto name = text.substr (a, i - a);
        ++i;
        size_t end = i;
        while (end < n && text[end] != '\n' && text[end] != '\r' && text[end] != '<')
        {
            if (std::isspace ((unsigned char) text[end]))
            {
                size_t k = end;
                while (k < n && (text[k] == ' ' || text[k] == '\t'))
                    ++k;
                size_t w = k;
                while (w < n && isName (text[w]))
                    ++w;
                if (w > k && w < n && text[w] == '=')
                    break; // the next opcode
                end = k;
                continue;
            }
            ++end;
        }
        opcode (name, trim (text.substr (i, end - i)));
        i = end;
    }
}

bool number (const std::string& s, double& out)
{
    const char* b = s.data();
    const char* e = b + s.size();
    if (b != e && *b == '+')
        ++b;
    return std::from_chars (b, e, out).ec == std::errc {};
}

struct Builder
{
    Instrument& result;
    const std::string folder;
    std::string defaultPath;
    int noteOffset = 0, octaveOffset = 0;

    int key (const std::string& v)
    {
        const int k = noteNumber (v);
        if (k < 0)
        {
            result.errors.push_back ("a bad note: " + v);
            return -1;
        }
        return std::clamp (k + noteOffset + 12 * octaveOffset, 0, 127);
    }
    double real (const std::string& name, const std::string& v)
    {
        double d = 0;
        if (!number (v, d))
            result.errors.push_back ("a bad value: " + name + "=" + v);
        return d;
    }
    int whole (const std::string& name, const std::string& v) { return int (std::lround (real (name, v))); }

    void apply (Region& r, const std::string& name, const std::string& v)
    {
        auto is = [&] (std::initializer_list<const char*> names) {
            for (auto* n : names)
                if (name == n)
                    return true;
            return false;
        };
        if (is ({ "sample" }))
        {
            const auto path = slashes (defaultPath + v);
            const bool absolute = path.size() > 1 && (path[0] == '/' || path[1] == ':');
            r.sample = v.size() && v[0] == '*' ? v : tidy (absolute ? path : folder + path);
        }
        else if (is ({ "lokey" }))
            r.lokey = key (v);
        else if (is ({ "hikey" }))
            r.hikey = key (v);
        else if (is ({ "key" }))
            r.lokey = r.hikey = r.keycenter = key (v);
        else if (is ({ "lovel" }))
            r.lovel = whole (name, v);
        else if (is ({ "hivel" }))
            r.hivel = whole (name, v);
        else if (is ({ "pitch_keycenter" }))
        {
            if (v != "sample")
                r.keycenter = key (v);
        }
        else if (is ({ "transpose" }))
            r.transpose = whole (name, v);
        else if (is ({ "tune", "pitch" }))
            r.tune = real (name, v);
        else if (is ({ "pitch_keytrack" }))
            r.keytrack = real (name, v);
        else if (is ({ "bend_up", "bendup" }))
            r.bendUp = whole (name, v);
        else if (is ({ "bend_down", "benddown" }))
            r.bendDown = whole (name, v);
        else if (is ({ "volume", "gain" }))
            r.volume = real (name, v);
        else if (is ({ "amplitude" }))
            r.amplitude = real (name, v);
        else if (is ({ "pan" }))
            r.pan = real (name, v);
        else if (is ({ "width" }))
            r.width = real (name, v);
        else if (is ({ "position" }))
            r.position = real (name, v);
        else if (is ({ "amp_veltrack" }))
            r.ampVeltrack = real (name, v);
        else if (name.rfind ("amp_velcurve_", 0) == 0)
        {
            double vel = 0;
            if (number (name.substr (13), vel))
                r.ampVelcurve.emplace_back (int (vel), real (name, v));
        }
        else if (is ({ "rt_decay" }))
            r.rtDecay = real (name, v);
        else if (is ({ "ampeg_delay" }))
            r.ampDelay = real (name, v);
        else if (is ({ "ampeg_attack" }))
            r.ampAttack = real (name, v);
        else if (is ({ "ampeg_hold" }))
            r.ampHold = real (name, v);
        else if (is ({ "ampeg_decay" }))
            r.ampDecay = real (name, v);
        else if (is ({ "ampeg_sustain" }))
            r.ampSustain = real (name, v);
        else if (is ({ "ampeg_release" }))
            r.ampRelease = real (name, v);
        else if (is ({ "ampeg_vel2attack" }))
            r.ampVel2Attack = real (name, v);
        else if (is ({ "ampeg_vel2decay" }))
            r.ampVel2Decay = real (name, v);
        else if (is ({ "ampeg_vel2release" }))
            r.ampVel2Release = real (name, v);
        else if (is ({ "ampeg_vel2sustain" }))
            r.ampVel2Sustain = real (name, v);
        else if (is ({ "offset" }))
            r.offset = (int64_t) real (name, v);
        else if (is ({ "end" }))
            r.end = (int64_t) real (name, v);
        else if (is ({ "loop_mode", "loopmode" }))
            r.loopMode = v == "no_loop" ? LoopMode::NoLoop
                       : v == "one_shot" ? LoopMode::OneShot
                       : v == "loop_continuous" ? LoopMode::Continuous
                       : v == "loop_sustain" ? LoopMode::Sustain
                                             : (result.errors.push_back ("a bad loop_mode: " + v), LoopMode::Default);
        else if (is ({ "loop_start", "loopstart" }))
            r.loopStart = (int64_t) real (name, v);
        else if (is ({ "loop_end", "loopend" }))
            r.loopEnd = (int64_t) real (name, v);
        else if (is ({ "trigger" }))
            r.trigger = v == "release" || v == "release_key" ? Trigger::Release
                      : v == "first" ? Trigger::First
                      : v == "legato" ? Trigger::Legato
                                      : Trigger::Attack;
        else if (is ({ "group", "polyphony_group" }))
            r.group = whole (name, v);
        else if (is ({ "off_by", "offby" }))
            r.offBy = whole (name, v);
        else if (is ({ "off_mode" }))
            r.offMode = v == "normal" ? OffMode::Normal : OffMode::Fast;
        else if (is ({ "off_time" }))
            r.offTime = real (name, v);
        else if (is ({ "seq_length" }))
            r.seqLength = std::max (1, whole (name, v));
        else if (is ({ "seq_position" }))
            r.seqPosition = std::max (1, whole (name, v));
        else if (is ({ "x_seq_random" }))
            r.seqRandom = v != "0" && v != "off" && v != "false";
        else if (is ({ "x_lointerval" }))
            r.loInterval = whole (name, v), r.byInterval = true;
        else if (is ({ "x_hiinterval" }))
            r.hiInterval = whole (name, v), r.byInterval = true;
        else if (is ({ "x_interval" }))
            r.loInterval = r.hiInterval = whole (name, v), r.byInterval = true;
        else if (is ({ "lorand" }))
            r.lorand = real (name, v);
        else if (is ({ "hirand" }))
            r.hirand = real (name, v);
        else if (is ({ "sw_lokey" }))
            r.swLokey = key (v);
        else if (is ({ "sw_hikey" }))
            r.swHikey = key (v);
        else if (is ({ "sw_last" }))
            r.swLast = key (v);
        else if (is ({ "sw_down" }))
            r.swDown = key (v);
        else if (is ({ "sw_up" }))
            r.swUp = key (v);
        else if (is ({ "sw_default" }))
            result.swDefault = key (v);
        else if (is ({ "locc64" }))
            r.locc64 = whole (name, v);
        else if (is ({ "hicc64" }))
            r.hicc64 = whole (name, v);
        else if (is ({ "fil_type", "filtype" }))
            r.filter = v == "lpf_1p" ? Region::Filter::LowPass1
                     : v == "hpf_1p" ? Region::Filter::HighPass1
                     : v == "hpf_2p" ? Region::Filter::HighPass2
                     : v == "bpf_2p" ? Region::Filter::BandPass2
                                     : Region::Filter::LowPass2;
        else if (is ({ "cutoff" }))
            r.cutoff = real (name, v);
        else if (is ({ "resonance" }))
            r.resonance = real (name, v);
        else if (is ({ "fil_keytrack" }))
            r.filKeytrack = real (name, v);
        else if (is ({ "fil_keycenter" }))
            r.filKeycenter = key (v);
        else if (is ({ "fil_veltrack" }))
            r.filVeltrack = real (name, v);
        else if (is ({ "pitchlfo_delay" }))
            r.pitchLfoDelay = real (name, v);
        else if (is ({ "pitchlfo_freq" }))
            r.pitchLfoFreq = real (name, v);
        else if (is ({ "pitchlfo_depth" }))
            r.pitchLfoDepth = real (name, v);
        else if (is ({ "amplfo_delay" }))
            r.ampLfoDelay = real (name, v);
        else if (is ({ "amplfo_freq" }))
            r.ampLfoFreq = real (name, v);
        else if (is ({ "amplfo_depth" }))
            r.ampLfoDepth = real (name, v);
        else if (is ({ "group_label", "region_label" }))
            r.label = v;
        else if (is ({ "sw_label", "ampeg_dynamic", "master_label", "global_label" }) || name.rfind ("label_cc", 0) == 0)
        {
            // for people or for editors: nothing to do
        }
        else
            result.unknown.insert (name);
    }
};
} // namespace

int noteNumber (const std::string& raw)
{
    const auto text = trim (raw);
    if (text.empty())
        return -1;
    double d = 0;
    if (number (text, d))
        return int (std::lround (d));
    static const int semis[] { 9, 11, 0, 2, 4, 5, 7 }; // a b c d e f g
    const char letter = char (std::tolower ((unsigned char) text[0]));
    if (letter < 'a' || letter > 'g')
        return -1;
    int note = semis[letter - 'a'];
    size_t i = 1;
    if (i < text.size() && text[i] == '#')
        ++note, ++i;
    else if (i < text.size() && text[i] == 'b')
        --note, ++i;
    double octave = 0;
    if (!number (text.substr (i), octave))
        return -1;
    return (int (octave) + 1) * 12 + note;
}

Instrument parseSfz (const std::string& text, const std::string& folderIn)
{
    Instrument result;
    const auto folder = folderIn.empty() || folderIn.back() == '/' ? folderIn : folderIn + "/";
    std::map<std::string, std::string> defines;
    const auto flat = preprocess (text, folder, defines, result, 0);

    Builder builder { result, folder };
    enum Level { None, Control, Global, Master, Group, RegionLevel };
    Level level = None;
    Opcodes global, master, group, region;
    bool inRegion = false;
    auto finish = [&] {
        if (!inRegion)
            return;
        Region r;
        for (const auto* opcodes : { &global, &master, &group, &region })
            for (const auto& [name, value] : *opcodes)
                builder.apply (r, name, value);
        if (r.sample.empty())
            result.errors.push_back ("a region with no sample");
        else
            result.regions.push_back (std::move (r));
        region.clear();
        inRegion = false;
    };
    scan (
        flat,
        [&] (const std::string& name) {
            finish();
            if (name == "control")
                level = Control;
            else if (name == "global")
                level = Global, global.clear(), master.clear(), group.clear();
            else if (name == "master")
                level = Master, master.clear(), group.clear();
            else if (name == "group")
                level = Group, group.clear();
            else if (name == "region")
                level = RegionLevel, inRegion = true;
            else
                level = None; // <curve>, <effect>, <midi> and the like: their opcodes are not ours
        },
        [&] (const std::string& name, const std::string& value) {
            switch (level)
            {
                case Control:
                    if (name == "default_path")
                        builder.defaultPath = slashes (value);
                    else if (name == "x_width")
                        result.width = std::strtof (value.c_str(), nullptr);
                    else if (name == "x_dimension")
                        result.dimension = std::strtof (value.c_str(), nullptr);
                    else if (name == "note_offset")
                        builder.noteOffset = builder.whole (name, value);
                    else if (name == "octave_offset")
                        builder.octaveOffset = builder.whole (name, value);
                    else if (name.rfind ("label_cc", 0) != 0 && name.rfind ("set_cc", 0) != 0)
                        result.unknown.insert (name);
                    break;
                case Global: global.emplace_back (name, value); break;
                case Master: master.emplace_back (name, value); break;
                case Group: group.emplace_back (name, value); break;
                case RegionLevel: region.emplace_back (name, value); break;
                case None: break;
            }
        });
    finish();
    return result;
}

Instrument readSfz (const std::string& path)
{
    std::string text;
    if (!readFile (path, text))
    {
        Instrument none;
        none.errors.push_back ("cannot read " + path);
        return none;
    }
    return parseSfz (text, folderOf (path));
}
} // namespace ts
