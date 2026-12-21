// SPDX-License-Identifier: MIT
#include "Sf2.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>

namespace ts
{
namespace
{
std::filesystem::path toPath (const std::string& s) { return std::filesystem::path (std::u8string (s.begin(), s.end())); }

uint16_t u16 (const uint8_t* p) { return uint16_t (p[0] | p[1] << 8); }
uint32_t u32 (const uint8_t* p) { return uint32_t (p[0] | p[1] << 8 | p[2] << 16 | uint32_t (p[3]) << 24); }

struct SampleHeader
{
    std::string name;
    uint32_t start = 0, end = 0, loopStart = 0, loopEnd = 0, rate = 44100;
    int root = 60, correction = 0;
};
struct Generator
{
    uint16_t op;
    uint8_t lo, hi; // the amount, as two bytes (a range) or one signed word
    int value() const { return int16_t (uint16_t (lo | hi << 8)); }
};
struct Zone
{
    std::vector<Generator> gens;
};
struct Preset
{
    std::string name;
    int program = 0, bank = 0;
    std::vector<Zone> zones;
};
struct InstrumentDef
{
    std::string name;
    std::vector<Zone> zones;
};
/** What a SoundFont holds, without its sample data: read once per file and kept. */
struct Bank
{
    std::vector<Preset> presets;
    std::vector<InstrumentDef> instruments;
    std::vector<SampleHeader> samples;
    uint64_t smpl = 0, smplBytes = 0, sm24 = 0, sm24Bytes = 0; // where the sample data is in the file
    std::string error;
};

std::shared_ptr<const Bank> parse (const std::string& file)
{
    auto bank = std::make_shared<Bank>();
    std::ifstream in (toPath (file), std::ios::binary);
    if (!in)
    {
        bank->error = "cannot read " + file;
        return bank;
    }
    uint8_t head[12];
    in.read (reinterpret_cast<char*> (head), 12);
    if (!in || std::memcmp (head, "RIFF", 4) != 0 || std::memcmp (head + 8, "sfbk", 4) != 0)
    {
        bank->error = file + " is not a SoundFont 2";
        return bank;
    }
    std::map<std::string, std::vector<uint8_t>> hydra; // pdta's sub-chunks
    const uint64_t riffEnd = 8 + uint64_t (u32 (head + 4));
    uint64_t at = 12;
    while (at + 8 <= riffEnd)
    {
        uint8_t c[12];
        in.seekg (std::streamoff (at));
        in.read (reinterpret_cast<char*> (c), 12);
        if (!in)
            break;
        const uint32_t size = u32 (c + 4);
        if (std::memcmp (c, "LIST", 4) == 0)
        {
            const std::string kind (reinterpret_cast<char*> (c + 8), 4);
            uint64_t sub = at + 12;
            const uint64_t end = at + 8 + size;
            while (sub + 8 <= end)
            {
                uint8_t s[8];
                in.seekg (std::streamoff (sub));
                in.read (reinterpret_cast<char*> (s), 8);
                if (!in)
                    break;
                const std::string id (reinterpret_cast<char*> (s), 4);
                const uint32_t n = u32 (s + 4);
                if (kind == "sdta" && id == "smpl")
                    bank->smpl = sub + 8, bank->smplBytes = n;
                else if (kind == "sdta" && id == "sm24")
                    bank->sm24 = sub + 8, bank->sm24Bytes = n;
                else if (kind == "pdta")
                {
                    auto& v = hydra[id];
                    v.resize (n);
                    in.read (reinterpret_cast<char*> (v.data()), std::streamsize (n));
                }
                sub += 8 + n + (n & 1);
            }
        }
        at += 8 + size + (size & 1);
    }
    for (const char* need : { "phdr", "pbag", "pgen", "inst", "ibag", "igen", "shdr" })
        if (hydra[need].empty())
        {
            bank->error = file + " has no " + need;
            return bank;
        }
    if (bank->smplBytes == 0)
    {
        bank->error = file + " has no sample data";
        return bank;
    }
    auto records = [&] (const char* id, size_t size) { return hydra[id].size() / size; };
    auto gens = [&] (const char* bagId, const char* genId, size_t from, size_t to) {
        std::vector<Zone> zones;
        const auto& bag = hydra[bagId];
        const auto& gen = hydra[genId];
        for (size_t b = from; b < to && (b + 1) * 4 < bag.size() + 1 && (b + 2) * 4 <= bag.size(); ++b)
        {
            Zone z;
            const size_t g0 = u16 (&bag[b * 4]), g1 = u16 (&bag[(b + 1) * 4]);
            for (size_t g = g0; g < g1 && (g + 1) * 4 <= gen.size(); ++g)
                z.gens.push_back ({ u16 (&gen[g * 4]), gen[g * 4 + 2], gen[g * 4 + 3] });
            zones.push_back (std::move (z));
        }
        return zones;
    };
    auto name = [] (const uint8_t* p) {
        std::string s (reinterpret_cast<const char*> (p), 20);
        return s.substr (0, s.find ('\0'));
    };
    const auto& phdr = hydra["phdr"];
    for (size_t i = 0; i + 1 < records ("phdr", 38); ++i) // the last record only ends the list
    {
        const uint8_t* p = &phdr[i * 38];
        Preset preset { name (p), u16 (p + 20), u16 (p + 22), gens ("pbag", "pgen", u16 (p + 24), u16 (p + 38 + 24)) };
        bank->presets.push_back (std::move (preset));
    }
    const auto& inst = hydra["inst"];
    for (size_t i = 0; i + 1 < records ("inst", 22); ++i)
    {
        const uint8_t* p = &inst[i * 22];
        bank->instruments.push_back ({ name (p), gens ("ibag", "igen", u16 (p + 20), u16 (p + 22 + 20)) });
    }
    const auto& shdr = hydra["shdr"];
    for (size_t i = 0; i + 1 < records ("shdr", 46); ++i)
    {
        const uint8_t* p = &shdr[i * 46];
        SampleHeader s { name (p), u32 (p + 20), u32 (p + 24), u32 (p + 28), u32 (p + 32), u32 (p + 36), p[40], int (int8_t (p[41])) };
        if (s.root > 127)
            s.root = 60;
        bank->samples.push_back (s);
    }
    return bank;
}

std::shared_ptr<const Bank> bankOf (const std::string& file)
{
    static std::mutex lock;
    static std::map<std::string, std::shared_ptr<const Bank>> banks;
    std::scoped_lock l (lock);
    auto& b = banks[file];
    if (b == nullptr)
        b = parse (file);
    return b;
}

std::string fileOf (const std::string& path)
{
    const auto at = path.find_last_of ("@#");
    const auto dot = path.rfind (".sf2");
    return at != std::string::npos && dot != std::string::npos && at > dot ? path.substr (0, at) : path;
}

// the generators by their number in the specification
enum Op : uint16_t
{
    startOffset = 0, endOffset = 1, loopStartOffset = 2, loopEndOffset = 3, startCoarse = 4, vibLfoToPitch = 6, filterFc = 8, filterQ = 9,
    endCoarse = 12, pan = 17, delayVibLfo = 23, freqVibLfo = 24, delayVolEnv = 33, attackVolEnv = 34, holdVolEnv = 35, decayVolEnv = 36,
    sustainVolEnv = 37, releaseVolEnv = 38, instrument = 41, keyRange = 43, velRange = 44, loopStartCoarse = 45, keynum = 46, velocity = 47,
    attenuation = 48, loopEndCoarse = 50, coarseTune = 51, fineTune = 52, sampleId = 53, sampleModes = 54, scaleTuning = 56,
    exclusiveClass = 57, rootKey = 58, kOps = 61
};

/** The generators of one zone over its global zone; ranges apart. */
struct Values
{
    std::array<int, kOps> v {};
    std::array<bool, kOps> set {};
    int keyLo = 0, keyHi = 127, velLo = 0, velHi = 127;
    void take (const Zone& z)
    {
        for (const auto& g : z.gens)
        {
            if (g.op == keyRange)
                keyLo = g.lo, keyHi = g.hi;
            else if (g.op == velRange)
                velLo = g.lo, velHi = g.hi;
            else if (g.op < kOps)
                v[g.op] = g.value(), set[g.op] = true;
        }
    }
};
bool hasGen (const Zone& z, uint16_t op)
{
    return std::any_of (z.gens.begin(), z.gens.end(), [op] (const Generator& g) { return g.op == op; });
}

double seconds (int timecents) { return timecents <= -12000 ? 0.0 : std::pow (2.0, timecents / 1200.0); }
double hertz (int absoluteCents) { return 8.176 * std::pow (2.0, absoluteCents / 1200.0); }
} // namespace

bool isSf2 (const std::string& path)
{
    auto f = fileOf (path);
    std::transform (f.begin(), f.end(), f.begin(), [] (unsigned char c) { return char (std::tolower (c)); });
    return f.size() > 4 && f.compare (f.size() - 4, 4, ".sf2") == 0;
}

std::string sf2Preset (const std::string& path, int bank, int program, bool drums)
{
    if (path.find ('@') != std::string::npos)
        return path;
    const auto b = bankOf (path);
    if (!b->error.empty() || b->presets.empty())
        return {};
    auto has = [&] (int bk, int pr) {
        return std::any_of (b->presets.begin(), b->presets.end(), [&] (const Preset& p) { return p.bank == bk && p.program == pr; });
    };
    const int home = drums ? 128 : 0;
    int bk = drums ? 128 : bank, pr = program;
    if (!has (bk, pr))
        bk = home;
    if (!has (bk, pr))
    {
        pr = -1;
        for (const auto& p : b->presets)
            if (p.bank == home && (pr < 0 || p.program < pr))
                pr = p.program;
        if (pr < 0)
            return {};
    }
    return path + "@" + std::to_string (bk) + "/" + std::to_string (pr);
}

Instrument readSf2 (const std::string& path)
{
    Instrument out;
    const auto file = fileOf (path);
    const auto b = bankOf (file);
    if (!b->error.empty())
    {
        out.errors.push_back (b->error);
        return out;
    }
    int bank = 0, program = 0;
    if (const auto at = path.find ('@'); at != std::string::npos)
    {
        char* slash = nullptr;
        bank = int (std::strtol (path.c_str() + at + 1, &slash, 10));
        if (slash == nullptr || *slash != '/')
            out.errors.push_back ("no bank/program in " + path);
        else
            program = int (std::strtol (slash + 1, nullptr, 10));
    }
    const auto found = std::find_if (b->presets.begin(), b->presets.end(), [&] (const Preset& p) { return p.bank == bank && p.program == program; });
    if (found == b->presets.end())
    {
        out.errors.push_back ("no preset " + std::to_string (bank) + "/" + std::to_string (program) + " in " + file);
        return out;
    }
    const auto& preset = *found;
    // a preset's first zone without an instrument is its global zone, an instrument's first without a sample is its own
    const Zone* presetGlobal = !preset.zones.empty() && !hasGen (preset.zones.front(), instrument) ? &preset.zones.front() : nullptr;
    for (const auto& pz : preset.zones)
    {
        if (&pz == presetGlobal || !hasGen (pz, instrument))
            continue;
        Values pv;
        if (presetGlobal != nullptr)
            pv.take (*presetGlobal);
        pv.take (pz);
        const int instIndex = pv.v[instrument];
        if (instIndex < 0 || size_t (instIndex) >= b->instruments.size())
            continue;
        const auto& inst = b->instruments[size_t (instIndex)];
        const Zone* instGlobal = !inst.zones.empty() && !hasGen (inst.zones.front(), sampleId) ? &inst.zones.front() : nullptr;
        for (const auto& iz : inst.zones)
        {
            if (&iz == instGlobal || !hasGen (iz, sampleId))
                continue;
            Values v; // the instrument's own, then the preset's added
            v.v[filterFc] = 13500;
            v.v[scaleTuning] = 100;
            v.v[rootKey] = -1;
            v.v[keynum] = v.v[velocity] = -1;
            for (int op : { delayVolEnv, attackVolEnv, holdVolEnv, decayVolEnv, releaseVolEnv, delayVibLfo })
                v.v[size_t (op)] = -12000;
            if (instGlobal != nullptr)
                v.take (*instGlobal);
            v.take (iz);
            const int si = v.v[sampleId];
            if (si < 0 || size_t (si) >= b->samples.size())
                continue;
            for (size_t op = 0; op < kOps; ++op) // what a preset may add to: not the sample's addresses, ranges, keys or modes
                if (pv.set[op] && op != instrument && op != sampleId && op != sampleModes && op != exclusiveClass && op != rootKey && op != keynum
                    && op != velocity && op != startOffset && op != endOffset && op != loopStartOffset && op != loopEndOffset && op != startCoarse
                    && op != endCoarse && op != loopStartCoarse && op != loopEndCoarse)
                    v.v[op] += pv.v[op];
            const int keyLo = std::max (v.keyLo, pv.keyLo), keyHi = std::min (v.keyHi, pv.keyHi);
            const int velLo = std::max (v.velLo, pv.velLo), velHi = std::min (v.velHi, pv.velHi);
            if (keyLo > keyHi || velLo > velHi)
                continue;
            const auto& s = b->samples[size_t (si)];
            Region r;
            r.sample = file + "#" + std::to_string (si);
            r.label = inst.name;
            r.lokey = keyLo, r.hikey = keyHi;
            r.lovel = std::max (1, velLo), r.hivel = velHi;
            r.keycenter = v.v[rootKey] >= 0 ? v.v[rootKey] : s.root;
            r.tune = v.v[coarseTune] * 100.0 + v.v[fineTune] + s.correction;
            r.keytrack = v.v[scaleTuning];
            r.volume = -0.04 * v.v[attenuation]; // centibels, at the 0.4 most players use, as the banks are made for it
            r.pan = std::clamp (v.v[pan] / 5.0, -100.0, 100.0);
            r.ampDelay = seconds (v.v[delayVolEnv]);
            r.ampAttack = seconds (v.v[attackVolEnv]);
            r.ampHold = seconds (v.v[holdVolEnv]);
            r.ampDecay = seconds (v.v[decayVolEnv]);
            r.ampSustain = 100.0 * std::pow (10.0, -std::clamp (v.v[sustainVolEnv], 0, 1440) / 200.0);
            r.ampRelease = std::max (0.005, seconds (v.v[releaseVolEnv]));
            if (v.v[filterFc] < 13500)
            {
                r.cutoff = hertz (v.v[filterFc]);
                r.resonance = std::max (0, v.v[filterQ]) / 10.0;
            }
            if (v.v[vibLfoToPitch] != 0)
            {
                r.pitchLfoFreq = hertz (v.v[freqVibLfo]);
                r.pitchLfoDepth = v.v[vibLfoToPitch];
                r.pitchLfoDelay = seconds (v.v[delayVibLfo]);
            }
            if (v.v[exclusiveClass] > 0)
                r.group = r.offBy = 1000 + v.v[exclusiveClass]; // apart from the groups an SFZ might use
            if (v.v[keynum] >= 0)
                r.keytrack = 0, r.keycenter = r.keycenter - (v.v[keynum] - r.keycenter);
            // the sample's addresses: the sample is s.start..s.end, so all of them from s.start
            const int64_t start = v.v[startOffset] + 32768LL * v.v[startCoarse];
            const int64_t end = int64_t (s.end - s.start) + v.v[endOffset] + 32768LL * v.v[endCoarse];
            r.offset = std::max<int64_t> (0, start);
            r.end = std::max<int64_t> (r.offset, end - 1);
            const int mode = v.v[sampleModes] & 3;
            r.loopMode = mode == 1 ? LoopMode::Continuous : mode == 3 ? LoopMode::Sustain : LoopMode::NoLoop;
            r.loopStart = int64_t (s.loopStart) - int64_t (s.start) + v.v[loopStartOffset] + 32768LL * v.v[loopStartCoarse];
            r.loopEnd = int64_t (s.loopEnd) - int64_t (s.start) + v.v[loopEndOffset] + 32768LL * v.v[loopEndCoarse] - 1;
            if (r.loopMode != LoopMode::NoLoop && (r.loopStart < 0 || r.loopEnd <= r.loopStart))
                r.loopMode = LoopMode::NoLoop;
            out.regions.push_back (std::move (r));
        }
    }
    if (out.regions.empty())
        out.errors.push_back ("preset " + std::to_string (bank) + "/" + std::to_string (program) + " of " + file + " has no samples");
    return out;
}

std::shared_ptr<const Sample> readSf2Sample (const std::string& path, std::string& error)
{
    const auto hash = path.rfind ('#');
    const auto file = path.substr (0, hash);
    const auto b = bankOf (file);
    if (!b->error.empty())
    {
        error = b->error;
        return {};
    }
    const size_t index = size_t (std::strtoul (path.c_str() + hash + 1, nullptr, 10));
    if (hash == std::string::npos || index >= b->samples.size())
    {
        error = "no sample " + path;
        return {};
    }
    const auto& h = b->samples[index];
    if (h.end <= h.start || uint64_t (h.end) * 2 > b->smplBytes)
    {
        error = "sample " + h.name + " lies outside the data of " + file;
        return {};
    }
    std::ifstream in (toPath (file), std::ios::binary);
    const int64_t frames = int64_t (h.end - h.start);
    std::vector<int16_t> words (static_cast<size_t> (frames));
    in.seekg (std::streamoff (b->smpl + uint64_t (h.start) * 2));
    in.read (reinterpret_cast<char*> (words.data()), std::streamsize (frames * 2));
    std::vector<uint8_t> low;
    if (b->sm24Bytes >= h.end)
    {
        low.resize (size_t (frames));
        in.seekg (std::streamoff (b->sm24 + h.start));
        in.read (reinterpret_cast<char*> (low.data()), std::streamsize (frames));
    }
    if (!in)
    {
        error = "cannot read the sample " + h.name + " of " + file;
        return {};
    }
    auto s = std::make_shared<Sample>();
    s->channels = 1;
    s->rate = h.rate > 0 ? h.rate : 44100;
    s->frames = frames;
    std::vector<float> x (static_cast<size_t> (frames));
    for (int64_t i = 0; i < frames; ++i)
        x[size_t (i)] = low.empty() ? words[size_t (i)] / 32768.0f : float ((int32_t (words[size_t (i)]) * 256) | low[size_t (i)]) / 8388608.0f;
    const float* c[1] { x.data() };
    s->store (c, 1, frames); // 24-bit (sm24) is kept to 16
    if (h.loopEnd > h.loopStart && h.loopStart >= h.start)
    {
        s->loopStart = int64_t (h.loopStart - h.start);
        s->loopEnd = int64_t (h.loopEnd - h.start) - 1;
    }
    return s;
}
} // namespace ts
