#pragma once
#include "Dsp.h"
#include "Params.h"

namespace ondes
{
struct MidiEvent { int pos; std::uint8_t status, d1, d2; };

constexpr int kSynthCh = 16;   // internal channel of the free-running sequencer
constexpr int kRibbonCh = 17;  // internal channel of the Ribbon in Play mode

/** Raw (un-curved) controller state of one MIDI channel, i.e. of one MPE note while it is held. */
struct ChannelState
{
    float bend = 0, pressure = 0, timbre = 0; // bend -1..1, others 0..1
    bool pressureSeen = false;
    int rpnMsb = 127, rpnLsb = 127;
};

/** Everything that applies to the whole instrument rather than to one note. */
struct GlobalExpression
{
    float bendSemis = 0, wheel = 0, expression = 1, timbre = 0, aftertouch = 0;
    float ribbonSemis = 0, ribbonPos = 0, ribbonVib = 0, seqMod = 0;
    double vibPhase = 0, lfoPos[2] { 0, 0 };
    float gateDry = 1, gateB = 0, gateC = 0;
    double tuneSemis = 0;
    bool mpe = false;
};

/** Vibrato waveform: 0 = sine, 0.5 = triangle, 1 = softened square. */
inline float vibratoShape (double phase, float shape) noexcept
{
    const float s = std::sin (float (kTwoPi * (phase - std::floor (phase))));
    const float tri = std::asin (s) * 0.63662f;
    if (shape < 0.5f) return lerp (s, tri, shape * 2);
    return lerp (tri, std::tanh (3.0f * s), shape * 2 - 1);
}

/** The Ribbon: a global continuous pitch surface, separate from per-note MPE pitch. */
class RibbonEngine
{
public:
    void reset() noexcept { s1 = s2 = 0; phase = 0; vib = 0; }

    struct Input { float position; bool touched; float range; int quant, scale, root; double reference; float glide, ret; float vibDepth, vibRate, vibShape; };

    /** Jump straight to a position: used when a finger lands in Play mode. */
    void land (const Input& in) noexcept { s1 = s2 = target (in); vib = 0; }

    /** Returns the pitch offset in semitones after n samples. */
    float advance (const Input& in, int n, double sr) noexcept
    {
        const float t = target (in);
        // Two cascaded one-poles: continuous value *and* slope, so there is no corner to hear.
        const float k = smoothCoef (n, 0.002 + 0.18 * (in.touched ? in.glide : in.ret), sr);
        s1 += (t - s1) * k;
        s2 += (s1 - s2) * k;
        const bool on = in.touched || std::abs (in.position) > 1.0e-3f;
        vib += ((on ? 1.0f : 0.0f) - vib) * smoothCoef (n, 0.12, sr);
        phase += n * in.vibRate / sr;
        phase -= std::floor (phase);
        return s2;
    }
    float vibrato (const Input& in) const noexcept { return vib * in.vibDepth * 0.01f * vibratoShape (phase, in.vibShape); }

    static float target (const Input& in) noexcept
    {
        const float raw = in.position * in.range;
        if (in.quant == 0) return raw;
        if (in.quant == 1) return std::round (raw);
        static constexpr std::uint16_t scales[] = { 0xAB5, 0x5AD, 0x9AD, 0x6AD, 0x295, 0x4E9, 0x555, 0x6DB };
        const int ref = int (std::lround (in.reference));
        const auto mask = scales[std::clamp (in.scale, 0, 7)];
        const auto inScale = [&] (int semis) { return (mask >> ((((ref + semis - in.root) % 12) + 12) % 12)) & 1; };
        const int c = int (std::lround (raw));
        for (int d = 0; d < 7; ++d) // nearest allowed degree, preferring the side the finger is on
        {
            const int first = raw >= float (c) ? c + d : c - d, second = raw >= float (c) ? c - d : c + d;
            if (inScale (first)) return float (first);
            if (inScale (second)) return float (second);
        }
        return raw;
    }
private:
    float s1 = 0, s2 = 0, vib = 0; double phase = 0;
};

/** Per-voice vibrato with three behavioural models. Output in semitones. */
class Vibrato
{
public:
    void start (std::uint32_t seed) noexcept { rateN.seed (seed); depthN.seed (seed * 31 + 7); driftN.seed (seed * 131 + 3); age = 0; phase = 0; }

    float advance (int n, double sr, const float* p, int type, bool global, double globalPhase,
                   float depthCents, float rateMod, float gesture) noexcept
    {
        const double dt = n / sr;
        age += dt;
        const float onset = clamp01 (float ((age - p[P::vDelay]) / std::max (0.01, double (p[P::vAttack]))));
        const float irregular = p[P::vRandom] + (type == 0 ? 0.25f : 0.0f);
        const float rn = rateN.advance (dt * 1.7), dn = depthN.advance (dt * 2.3);
        float rate = p[P::vRate] * std::exp2 (rateMod) * (1 + 0.16f * irregular * rn);
        float depth = depthCents * onset * onset * (3 - 2 * onset) * (1 + 0.45f * irregular * dn);
        if (type == 2) { rate *= 0.85f + 0.35f * gesture; depth *= 0.08f + 1.4f * gesture; }
        phase += dt * rate;
        phase -= std::floor (phase);
        const double ph = global ? globalPhase : phase;
        float s = vibratoShape (ph, p[P::vShape]);
        if (type == 0) s = (s + 0.12f * std::sin (float (2 * kTwoPi * ph)) - 0.05f) * 0.95f; // finger leans to one side
        return 0.01f * (depth * s + p[P::vDrift] * driftN.advance (dt * 0.35));
    }
private:
    SmoothNoise rateN, depthN, driftN; double age = 0, phase = 0;
};
}
