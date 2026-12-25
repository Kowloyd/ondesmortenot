#include "FactoryPresets.h"
#include "FactoryTrims.h"
#include <algorithm>
#include <cstdlib>
#include <string>
#include <string_view>

namespace ondes
{
namespace
{
constexpr const char* categories[kNumCategories] = { "Classic Ondes", "Pure Electronic", "Vocal Expressions", "Cinematic",
                                                     "Resonant", "Experimental", "Atmospheric", "Hybrid Textures" };

// Recipe grammar (space separated):
//   @family            start from a family patch
//   id=value           any parameter from Params.def
//   source>dest:amt    next free modulation route
//   seq=0,7,-,12       sequencer notes ("-" = step off); also sgate=, svel=, smod=
struct Family { const char* name; const char* recipe; };
constexpr Family families[] = {
    { "ondes", "opMode=0 voiceMode=1 gOn=1 gTime=.08 aWave=1 aLevel=.85 fCut=6500 fEnv=.05 aA=.05 aR=.18 vDepth=7 vRate=5.8 revMix=.2 velAmt=.35 timbTarget=1 timbAmt=.4 rbRange=24" },
    { "elec",  "opMode=1 aWave=2 aLevel=.6 bLevel=.5 fCut=3200 fEnv=.25 aA=.01 aR=.3 vDepth=3 vDelay=.6 revMix=.14 revMode=0" },
    { "vocal", "opMode=1 voiceMode=0 aWave=1 aLevel=.35 bLevel=.75 bMorph=.75 bAmount=.75 fCut=3600 fEnv=.08 aA=.12 aR=.35 vDepth=11 vRate=5.3 vDelay=.3 vAttack=.8 vDrift=4 revMix=.26 timbTarget=0 timbAmt=.35" },
    { "cine",  "opMode=3 aWave=2 aLevel=.5 bLevel=.55 cLevel=.6 cModel=2 cDecay=5 cExcite=.8 fCut=2200 fEnv=.3 aA=1.1 aD=2 aS=.8 aR=2.4 tA=1.8 tD=3 tS=.6 tR=2 revMix=.38 revDecay=5.5 revSize=.85 vDepth=4" },
    { "reso",  "opMode=2 aOn=1 aLevel=.5 bLevel=.4 cLevel=.85 cDecay=4 cExcite=.15 aA=.002 aD=.4 aS=.3 aR=.5 vDepth=0 vDrift=.5 revMix=.18 velAmt=.8 timbTarget=2 timbAmt=.4 fCut=7000" },
    { "exp",   "opMode=3 aLevel=.4 bLevel=.6 cLevel=.6 cExcite=.7 cDecay=3 fCut=5000 aA=.04 aR=.9 vDepth=2 revMix=.25" },
    { "atmo",  "opMode=3 aWave=0 aLevel=.45 bLevel=.45 cLevel=.6 cModel=1 cExcite=.9 cDecay=8 fCut=3000 aA=2.2 aD=3 aS=.85 aR=4 tA=3 tS=.7 tR=4 revMode=1 revSize=.95 revDecay=9 revMix=.48 vDepth=3 vDrift=4 velAmt=.3" },
    { "hyb",   "opMode=3 aWave=1 aLevel=.55 bLevel=.5 cLevel=.65 cDecay=3 cExcite=.45 fCut=5200 fEnv=.2 aA=.02 aD=.8 aS=.7 aR=.6 vDepth=5 revMix=.24" },
};

constexpr FactoryPreset presets[] = {
#include "FactoryPresets.inc"
};
static_assert (sizeof (presets) / sizeof (presets[0]) == kNumFactoryPresets);

constexpr const char* srcKeys[] = { "none", "lfo1", "lfo2", "amp", "env", "vel", "at", "press", "timb", "rib", "whl", "rnd", "key", "exp", "seq" };
constexpr const char* dstKeys[] = { "none", "pitch", "pitchA", "pitchB", "lvlA", "lvlB", "lvlC", "bal", "morph", "fm", "cut", "fres", "body", "mat", "vibD", "vibR", "pan", "spec", "xp", "ampl" };

template <std::size_t N> int indexOf (const char* const (&list)[N], std::string_view k) noexcept
{
    for (std::size_t i = 0; i < N; ++i) if (k == list[i]) return int (i);
    return -1;
}
float number (std::string_view s) { return std::strtof (std::string (s).c_str(), nullptr); }

bool apply (std::string_view r, float* v, int& route)
{
    while (! r.empty())
    {
        const auto end = std::min (r.find (' '), r.size());
        const auto tok = r.substr (0, end);
        r.remove_prefix (std::min (end + 1, r.size()));
        if (tok.empty()) continue;
        if (tok[0] == '@')
        {
            bool found = false;
            for (auto& f : families) if (tok.substr (1) == f.name) found = apply (f.recipe, v, route);
            if (! found) return false;
            continue;
        }
        if (const auto gt = tok.find ('>'); gt != tok.npos)
        {
            const auto colon = tok.find (':');
            const int s = indexOf (srcKeys, tok.substr (0, gt)), d = indexOf (dstKeys, tok.substr (gt + 1, colon - gt - 1));
            if (s < 1 || d < 1 || colon == tok.npos || route >= 8) return false;
            const int b = P::m1Src + route++ * (P::m2Src - P::m1Src);
            v[b] = float (s); v[b + 1] = float (d); v[b + 2] = number (tok.substr (colon + 1));
            continue;
        }
        const auto eq = tok.find ('=');
        if (eq == tok.npos) return false;
        const auto key = tok.substr (0, eq);
        auto val = tok.substr (eq + 1);
        const int field = key == "seq" ? 1 : key == "sgate" ? 2 : key == "svel" ? 3 : key == "smod" ? 4 : 0;
        if (field > 0)
        {
            int n = 0;
            for (; ! val.empty() && n < 16; ++n)
            {
                const auto c = std::min (val.find (','), val.size());
                const auto item = val.substr (0, c);
                const int b = P::s1On + n * (P::s2On - P::s1On);
                if (field == 1) v[b] = item == "-" ? 0.0f : 1.0f;
                if (item != "-") v[b + field] = number (item);
                val.remove_prefix (std::min (c + 1, val.size()));
            }
            if (field == 1) { v[P::sqLen] = float (n); v[P::sqOn] = 1; }
            continue;
        }
        const int id = findParam (key);
        if (id < 0) return false;
        const float x = number (val);
        if (x < paramInfo (id).min - 1.0e-4f || x > paramInfo (id).max + 1.0e-4f) return false;
        v[id] = x;
    }
    return true;
}
}

const char* categoryName (int c) noexcept { return categories[std::clamp (c, 0, kNumCategories - 1)]; }
const FactoryPreset& factoryPreset (int i) noexcept { return presets[std::clamp (i, 0, kNumFactoryPresets - 1)]; }

bool loadFactoryPreset (int i, float* v, bool applyTrim)
{
    for (int k = 0; k < P::count; ++k) v[k] = paramInfo (k).def;
    int route = 0;
    const bool ok = apply (factoryPreset (i).recipe, v, route);
    if (applyTrim) v[P::masterVol] = std::clamp (v[P::masterVol] + factoryTrimDb[i], -40.0f, 6.0f);
    return ok;
}
}
