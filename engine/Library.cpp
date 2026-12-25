// SPDX-License-Identifier: MIT
#include "Library.h"
#include "Sf2.h"

#include <algorithm>

#include <filesystem>
#include <fstream>
#include <map>
#include <tuple>
#include <sstream>

namespace fs = std::filesystem;

namespace ts
{
std::string Address::text() const { return std::to_string (msb) + "/" + std::to_string (lsb) + "/" + std::to_string (program); }

namespace
{
fs::path toPath (const std::string& s) { return fs::path (std::u8string (s.begin(), s.end())); }
std::string fromPath (const fs::path& p)
{
    const auto u = p.u8string();
    return std::string (u.begin(), u.end());
}
bool number (const std::string& s, int& out)
{
    if (s.empty() || s.size() > 3 || s.find_first_not_of ("0123456789") != std::string::npos)
        return false;
    out = std::stoi (s);
    return out <= 127;
}
bool field (const std::string& s, int& out) // * or 0..127
{
    if (s == "*")
    {
        out = -1;
        return true;
    }
    return number (s, out);
}
} // namespace

void Library::add (const std::string& path)
{
    std::error_code e;
    if (fs::is_directory (toPath (path), e))
    {
        std::vector<fs::path> maps; // in name order, so which map overrides which is the same on every machine
        for (const auto& f : fs::directory_iterator (toPath (path), e))
            if (f.is_regular_file() && f.path().extension() == ".tsv")
                maps.push_back (f.path());
        std::sort (maps.begin(), maps.end());
        for (const auto& m : maps)
            addMap (fromPath (m));
        addKits (path, 0);
    }
    else if (fs::is_regular_file (toPath (path), e))
        addMap (path);
    else
        problems_.push_back ("no such library: " + path);
}

void Library::addKits (const std::string& folder, int depth)
{
    std::error_code e;
    for (const auto& f : fs::directory_iterator (toPath (folder), e))
    {
        if (!f.is_directory())
            continue;
        const auto name = fromPath (f.path().filename());
        int msb = 0, lsb = 0, program = 0;
        if (name.size() > 12 && name[3] == '-' && name[7] == '-' && name[11] == '-' && number (name.substr (0, 3), msb)
            && number (name.substr (4, 3), lsb) && number (name.substr (8, 3), program))
        {
            const auto sfz = f.path() / toPath (name + ".sfz");
            if (fs::is_regular_file (sfz, e))
                entries_.push_back ({ msb == 126 || msb == 127, msb, lsb, program, program, 0, 127, fromPath (sfz) });
        }
        else if (depth == 0)
            addKits (fromPath (f.path()), 1);
    }
}

void Library::addMap (const std::string& file)
{
    std::ifstream in (toPath (file));
    const auto base = toPath (file).parent_path();
    std::map<std::string, fs::path> names;
    std::string line;
    for (int n = 1; std::getline (in, line); ++n)
    {
        if (const auto hash = line.find ('#'); hash != std::string::npos)
            line.erase (hash);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
            line.pop_back();
        if (line.find_first_not_of (" \t") == std::string::npos)
            continue;
        const auto where = file + ":" + std::to_string (n) + ": ";
        auto resolve = [&] (std::string p) {
            if (!p.empty() && p[0] == '$')
            {
                const auto slash = p.find ('/');
                const auto name = p.substr (1, slash == std::string::npos ? std::string::npos : slash - 1);
                if (!names.count (name))
                {
                    problems_.push_back (where + "no $" + name);
                    return fs::path();
                }
                return slash == std::string::npos ? names[name] : names[name] / toPath (p.substr (slash + 1));
            }
            const auto q = toPath (p);
            return q.is_absolute() ? q : base / q;
        };
        if (line[0] == '$')
        {
            const auto eq = line.find ('=');
            if (eq == std::string::npos)
            {
                problems_.push_back (where + "a name without =");
                continue;
            }
            auto name = line.substr (1, eq - 1), value = line.substr (eq + 1);
            while (!name.empty() && (name.back() == ' ' || name.back() == '\t'))
                name.pop_back();
            value.erase (0, value.find_first_not_of (" \t"));
            names[name] = resolve (value).lexically_normal();
            continue;
        }
        std::istringstream words (line);
        std::string kind, msb, lsb, program, sfz;
        if (line.rfind ("label", 0) == 0)
        {
            words >> kind >> msb >> lsb >> program;
            std::string rest;
            std::getline (words, rest);
            rest.erase (0, rest.find_first_not_of (" \t"));
            std::vector<std::string> parts;
            for (size_t from = 0;;)
            {
                const auto tab = rest.find ('\t', from);
                parts.push_back (rest.substr (from, tab == std::string::npos ? std::string::npos : tab - from));
                if (tab == std::string::npos)
                    break;
                from = tab + 1;
            }
            Address a;
            if (kind != "label" || !number (msb, a.msb) || !number (lsb, a.lsb) || !number (program, a.program) || parts.size() != 3
                || parts[0].empty() || parts[2].empty())
            {
                problems_.push_back (where + "a label is: label <msb> <lsb> <program> <category><TAB><type><TAB><name>: " + line);
                continue;
            }
            if (std::find (categories_.begin(), categories_.end(), parts[0]) == categories_.end())
                categories_.push_back (parts[0]);
            labels_.push_back ({ a, { parts[0], parts[1], parts[2] } });
            continue;
        }
        words >> kind >> msb >> lsb >> program;
        std::getline (words, sfz);
        sfz.erase (0, sfz.find_first_not_of (" \t"));
        Entry entry;
        // after the path, a tab and "keys <low>-<high>": the keys the instrument plays here; others are left out (a GM guitar standing in
        // for a Mega Voice plays its notes, not the noises it keeps above key 95: the user heard them as blips, 2026-12-19)
        if (const auto tab = sfz.find ('\t'); tab != std::string::npos)
        {
            std::istringstream rest (sfz.substr (tab + 1));
            std::string word, range;
            rest >> word >> range;
            const auto dash = range.find ('-');
            if (word != "keys" || dash == std::string::npos || !number (range.substr (0, dash), entry.keyLow)
                || !number (range.substr (dash + 1), entry.keyHigh) || entry.keyLow > entry.keyHigh)
            {
                problems_.push_back (where + "after the file, only \"keys <low>-<high>\": " + line);
                continue;
            }
            sfz.erase (tab);
            while (!sfz.empty() && sfz.back() == ' ')
                sfz.pop_back();
        }
        entry.drums = kind == "drums";
        int low = -1, high = -1;
        const auto dash = program.find ('-');
        const bool programOk = dash == std::string::npos ? field (program, low) && ((high = low), true)
                                                         : number (program.substr (0, dash), low) && number (program.substr (dash + 1), high);
        if ((kind != "melodic" && kind != "drums") || !field (msb, entry.msb) || !field (lsb, entry.lsb) || !programOk || sfz.empty())
        {
            problems_.push_back (where + "not understood: " + line);
            continue;
        }
        entry.low = low;
        entry.high = high;
        // a SoundFont's preset, "x.sf2@bank/program": the file is what must be there, the preset goes along
        std::string preset;
        if (const auto at = sfz.rfind ('@'); at != std::string::npos && isSf2 (sfz.substr (0, at)))
        {
            preset = sfz.substr (at);
            sfz.erase (at);
        }
        const auto path = resolve (sfz);
        std::error_code e;
        if (path.empty())
            continue;
        if (!fs::is_regular_file (path, e))
        {
            problems_.push_back (where + "no such file: " + fromPath (path));
            continue;
        }
        entry.sfz = fromPath (path.lexically_normal()) + preset;
        entries_.push_back (std::move (entry));
    }
}

std::string Library::find (Address a, bool drums) const
{
    const auto* e = entryFor (a, drums);
    return e != nullptr ? e->sfz : std::string();
}

std::pair<int, int> Library::keys (Address a, bool drums) const
{
    const auto* e = entryFor (a, drums);
    return e != nullptr ? std::pair { e->keyLow, e->keyHigh } : std::pair { 0, 127 };
}

const Library::Entry* Library::entryFor (Address a, bool drums) const
{
    auto search = [&] (Address want, bool anyProgram = false) -> const Entry* {
        const Entry* best = nullptr;
        int bestScore = -1;
        for (const auto& e : entries_) // of two equal entries the later wins: a map read later overrides
        {
            if (e.drums != drums)
                continue;
            const bool programFits = anyProgram || e.low < 0 || (want.program >= e.low && want.program <= e.high);
            if ((e.msb >= 0 && e.msb != want.msb) || (e.lsb >= 0 && e.lsb != want.lsb) || !programFits)
                continue;
            const int score = (e.msb >= 0 ? 8 : 0) + (e.lsb >= 0 ? 4 : 0) + (e.low < 0 ? 0 : e.low == e.high ? 2 : 1);
            if (score >= bestScore)
            {
                best = &e;
                bestScore = score;
            }
        }
        return best;
    };
    if (const auto* e = search (a))
        return e;
    if (!drums)
    {
        // an instrument rather than silence: a bank nothing here names holds a variation of the sound the same program has in bank 0
        // (GS numbers the variation in the MSB, General MIDI 2 in the LSB of its melodic bank 121, XG in the LSB of bank 0), so that
        // sound plays, as a GS or XG module does for a variation it lacks. Never for bank 8 or 64: there the program is not General
        // MIDI's (the arranger keyboard's own bank, where 8/5/18 is a bass and 0/0/18 an organ; XG's effects), so it would be another
        // kind of instrument
        if (a.msb == 8 || a.msb == 64 || (a.msb == 0 && a.lsb == 0))
            return nullptr;
        return search ({ 0, 0, a.program });
    }
    if (a.msb != 126 && a.msb != 127) // GM sends no bank for drums: a map can name its kit as drums 0 * *; else Yamaha's numbers
        if (const auto* e = search ({ 127, a.lsb, a.program }))
            return e;
    // a kit rather than silence: the bank's first kit, then the standard kit (127/0/0); percussion (126) only if asked for exactly
    if (a.msb == 126)
        return nullptr;
    if (const auto* e = search ({ 127, a.lsb, 0 }, true))
        return e;
    if (const auto* e = search ({ 127, 0, 0 }))
        return e;
    for (const auto& e : entries_)
        if (e.drums && e.msb != 126)
            return &e;
    return nullptr;
}
namespace
{
bool kitAddress (Address a) { return a.msb == 126 || a.msb == 127; }
} // namespace

std::vector<Item> Library::items() const
{
    std::vector<Item> out;
    std::map<std::tuple<bool, int, int, int>, size_t> at;
    for (const auto& e : entries_)
    {
        if (e.low < 0 || (e.drums && (e.msb < 0 || e.lsb < 0)))
            continue;
        for (int p = e.low; p <= e.high; ++p)
        {
            const Address a { std::max (e.msb, 0), std::max (e.lsb, 0), p };
            const auto key = std::make_tuple (e.drums, a.msb, a.lsb, a.program);
            if (!at.count (key))
            {
                at[key] = out.size();
                out.push_back ({ e.drums, a, {}, {}, {}, {} });
            }
        }
    }
    for (auto& i : out)
    {
        i.sfz = find (i.address, i.drums); // the one that plays there
        auto stem = fromPath (toPath (i.sfz).stem()); // a kit folder's name after its numbers, else the file's
        if (stem.size() > 12 && stem[3] == '-' && stem[7] == '-' && stem[11] == '-')
            stem = stem.substr (12);
        i.name = stem;
        for (const auto& [a, label] : labels_) // the later wins
            if (a == i.address && kitAddress (a) == i.drums)
            {
                i.category = label.category;
                i.type = label.type;
                i.name = label.name;
            }
    }
    auto rank = [&] (const std::string& c) {
        const auto f = std::find (categories_.begin(), categories_.end(), c);
        return c.empty() ? int (categories_.size()) + 1 : int (f - categories_.begin());
    };
    std::stable_sort (out.begin(), out.end(), [&] (const Item& a, const Item& b) {
        if (rank (a.category) != rank (b.category))
            return rank (a.category) < rank (b.category);
        if (a.drums != b.drums)
            return b.drums;
        if (a.type != b.type)
            return a.type < b.type;
        return a.name < b.name;
    });
    return out;
}

std::string Library::nameOf (Address a, bool drums) const
{
    if (kitAddress (a) != drums)
        return {};
    // only what plays at the address itself, not a stand-in for it (a kit not there gives the standard kit)
    bool there = false;
    for (const auto& e : entries_)
        there = there
             || (e.drums == drums && (e.msb == a.msb || (!drums && e.msb < 0)) && (e.lsb == a.lsb || (!drums && e.lsb < 0)) && e.low >= 0
                 && a.program >= e.low && a.program <= e.high);
    if (!there)
        return {};
    for (auto l = labels_.rbegin(); l != labels_.rend(); ++l)
        if (l->first == a)
            return l->second.name;
    return {};
}
} // namespace ts
