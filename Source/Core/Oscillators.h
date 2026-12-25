#pragma once
#include "Dsp.h"

namespace ondes
{
/** ENGINE A - pure tone oscillator. Two detunable layers, stereo spread when detuned. */
class PureOscillator
{
public:
    enum Wave { sine, triangle, softSaw, softSquare, pulse, custom };
    struct Settings { int wave; float detune, pulseWidth; const float* harmonics; };

    void start (double phase, float offset) noexcept
    {
        ph[0] = cyclesToPhase (phase);
        ph[1] = cyclesToPhase (phase + offset);
        previous = current = -1;
    }

    /** Adds to l/r. hz0 -> hz1 is ramped so that glides and vibrato are sample-smooth. */
    void render (float* l, float* r, int n, double hz0, double hz1, double sr, const Settings& s) noexcept
    {
        if (current < 0) current = previous = s.wave;
        if (s.wave != current && fade <= 0) { previous = current; current = s.wave; fade = 1; }

        const bool two = s.detune > 0.01f;
        layer = std::clamp (layer + (two ? n : -n) / float (0.02 * sr), 0.0f, 1.0f);
        const double det = semisToRatio (s.detune * 0.005);
        const float fadeStep = float (1.0 / (0.012 * sr));
        const float centre = 1.0f - 0.35f * layer; // keep loudness constant while the 2nd layer enters
        const float f0 = fade;
        for (int k = 0; k < (layer > 0 ? 2 : 1); ++k)
        {
            fade = f0;
            const double m = k == 0 ? (two ? 1.0 / det : 1.0) : det;
            const float nearSide = k == 0 ? centre : 0.65f * layer, farSide = k == 0 ? centre * (1 - 0.7f * layer) : 0.2f * layer;
            const float gl = k == 0 ? nearSide : farSide, gr = k == 0 ? farSide : nearSide;
            const double top = std::max (hz0, hz1) * m;
            const auto lev = WaveTables::levelFor (top, sr);
            double inc = hz0 * m / sr;
            const double dInc = (hz1 - hz0) * m / (sr * n);
            auto& p = ph[k];
            for (int i = 0; i < n; ++i)
            {
                float v = wave (current, p, lev, top, sr, s);
                if (fade > 0) { v = lerp (v, wave (previous, p, lev, top, sr, s), fade); fade -= fadeStep; }
                l[i] += v * gl; r[i] += v * gr;
                p += cyclesToPhase (inc); inc += dInc;
            }
        }
        if (fade <= 0) previous = current;
    }

private:
    float wave (int w, std::uint32_t p, const WaveTables::Level& lev, double hz, double sr, const Settings& s) const noexcept
    {
        switch (w)
        {
            case sine:       return sinPhase (p) * 0.8f;
            case triangle:   return tables->read (WaveTables::triangle, lev, p);
            case softSaw:    return tables->read (WaveTables::softSaw, lev, p);
            case softSquare: return tables->read (WaveTables::softSquare, lev, p);
            case pulse:      return 0.8f * (tables->read (WaveTables::saw, lev, p)
                                          - tables->read (WaveTables::saw, lev, p + cyclesToPhase (s.pulseWidth)));
            default:
            {
                float v = 0, e = 0.05f;
                for (int h = 0; h < 8; ++h)
                {
                    const float a = s.harmonics[h];
                    const float room = clamp01 (float ((0.48 * sr - hz * (h + 1)) / (0.05 * sr)));
                    v += a * room * sinPhase (p * std::uint32_t (h + 1));
                    e += a * a;
                }
                return v * 0.8f / std::sqrt (e);
            }
        }
    }

    const WaveTables* tables = &WaveTables::get();
    std::uint32_t ph[2] {};
    int current = -1, previous = -1;
    float fade = 0, layer = 0;
};

/** ENGINE B - additive oscillator: 24 partials, spectral morphing, FM and moving spectra. */
class HarmonicOscillator
{
public:
    static constexpr int partials = 24;
    struct Settings
    {
        float amount, balance, morph, fmAmount, fmRate, shape, detune, move;
        float moveAmt, movePhase, moveWidth, movePos;   // Spectral Movement module
        float harmonicNoise;                            // Instability module
    };

    void start (std::uint32_t seed) noexcept
    {
        Rng rng (seed);
        for (int k = 0; k < partials; ++k) { ph[k] = k < 3 ? 0u : rng.next(); amp[k] = 0; noise[k].seed (rng.next()); }
        modPh = 0; fresh = true; drift = rng.uni();
    }

    void render (float* l, float* r, int n, double hz, double sr, const Settings& s) noexcept
    {
        // ---- control part: target amplitude of every partial
        float target[partials], energy = 0.02f;
        const float m = clamp01 (s.morph) * (structures - 1);
        const int m0 = std::min (structures - 2, int (m));
        const float mf = m - m0;
        const float bright = 0.15f + 2.2f * (1 - clamp01 (s.amount)) * (1 - clamp01 (s.amount));
        const float bal = std::clamp (s.balance, -1.0f, 1.0f);
        const double fmHz = hz * s.fmRate;
        // High notes leave less room for sidebands: the index backs off before anything could alias.
        const float index = std::min (s.fmAmount * s.fmAmount * 1.2f, std::max (0.0f, float ((0.44 * sr - hz) / fmHz) - 3.0f));
        drift += float (n * 0.13 / sr);
        const auto& log = logs();
        for (int k = 0; k < partials; ++k)
        {
            const int h = k + 1;
            float a = lerp (structure (m0, k), structure (m0 + 1, k), mf);
            a *= std::exp (-bright * k * 0.55f + s.shape * 1.1f * log[k]);
            if (k > 0) a *= (h & 1) ? 1 - std::max (0.0f, bal) : 1 + std::min (0.0f, bal);
            else a *= 1 - 0.7f * std::max (0.0f, bal);
            if (s.move > 0)
                a *= 1 + 0.9f * s.move * std::sin (float (kTwoPi) * (drift * (1 + 0.37f * k) + 0.21f * k));
            if (s.moveAmt > 0)
            {
                const float centre = (s.movePos + 0.45f * std::sin (float (kTwoPi) * s.movePhase)) * 3.2f;
                const float d = (log[k] - centre) / (0.15f + 1.1f * s.moveWidth);
                a *= lerp (1.0f, 0.08f + 4.5f * std::exp (-d * d), s.moveAmt);
            }
            if (s.harmonicNoise > 0) a *= std::exp2 (2.5f * s.harmonicNoise * noise[k].advance (n * (2.0 + 0.3 * k) / sr));
            energy += a * a;
            target[k] = a;
        }
        const float norm = 0.72f / std::sqrt (energy);
        const float inv = 1.0f / n;

        // ---- FM modulator shared by all partials (phase modulation, so tuning never moves)
        std::int32_t mod[kChunk];
        const auto mInc = cyclesToPhase (fmHz / sr);
        for (int i = 0; i < n; ++i) { mod[i] = std::int32_t (sinPhase (modPh) * index * (0.159155f * 1073741824.0f)); modPh += mInc; }

        // ---- audio part: partial-major loops, which vectorise on every compiler
        float odd[kChunk] {}, even[kChunk] {};
        for (int k = 0; k < partials; ++k)
        {
            const double h = k + 1;
            const double f = hz * h * (1.0 + s.detune * 0.0016 * h * h * (k & 1 ? 1.0 : 0.72));
            const double top = f + (index * h + 3.0 * std::min (1.0f, 6.0f * index)) * fmHz; // Carson bandwidth
            const float room = clamp01 (float ((0.48 * sr - top) / (0.06 * sr)));
            const float a1 = target[k] * norm * room;
            float a = fresh ? a1 : amp[k];
            const float da = (a1 - a) * inv;
            amp[k] = a1;
            const auto inc = cyclesToPhase (f / sr);
            auto p = ph[k];
            ph[k] = p + inc * std::uint32_t (n);
            if (a < 1.0e-6f && a1 < 1.0e-6f) continue;
            float* out = (k & 1) ? even : odd;
            const std::uint32_t depth = 4u * std::uint32_t (h);
            if (index > 1.0e-5f)
                for (int i = 0; i < n; ++i)
                    out[i] += (a + da * i) * sinPhase (p + inc * std::uint32_t (i) + depth * std::uint32_t (mod[i]));
            else
                for (int i = 0; i < n; ++i)
                    out[i] += (a + da * i) * sinPhase (p + inc * std::uint32_t (i));
        }
        fresh = false;
        const float w = 0.12f + 0.3f * s.detune;
        for (int i = 0; i < n; ++i)
        {
            l[i] += odd[i] * (1 + w) + even[i] * (1 - w);
            r[i] += odd[i] * (1 - w) + even[i] * (1 + w);
        }
    }

private:
    static constexpr int structures = 5;
    /** Harmonic structures the Morph control travels through: flute, saw, hollow, vocal, bell. */
public:
    static float structure (int s, int k) noexcept
    {
        static const auto table = []
        {
            std::array<std::array<float, partials>, structures> t {};
            for (int i = 0; i < partials; ++i)
            {
                const float h = float (i + 1);
                const auto bump = [h] (float c, float w) { return std::exp (-(h - c) * (h - c) / (w * w)); };
                t[0][std::size_t (i)] = h == 1 ? 1.0f : 0.22f * std::pow (h, -1.7f);
                t[1][std::size_t (i)] = 1.0f / h;
                t[2][std::size_t (i)] = (i & 1) ? 0.04f / h : 1.1f / std::pow (h, 0.9f);
                t[3][std::size_t (i)] = 0.55f / h + 0.75f * bump (3, 1.1f) + 0.4f * bump (8, 1.6f) + 0.18f * bump (15, 2.0f);
                t[4][std::size_t (i)] = 0.7f * bump (1, 0.4f) + 0.6f * bump (4, 0.6f) + 0.5f * bump (7, 0.6f)
                                      + 0.4f * bump (11, 0.7f) + 0.28f * bump (17, 0.8f) + 0.02f;
            }
            return t;
        }();
        return table[std::size_t (s)][std::size_t (k)];
    }
private:
    static const std::array<float, partials>& logs() noexcept
    {
        static const auto t = [] { std::array<float, partials> a {}; for (int i = 0; i < partials; ++i) a[std::size_t (i)] = std::log (float (i + 1)); return a; }();
        return t;
    }

    std::uint32_t ph[partials] {}, modPh = 0;
    float amp[partials] {}, drift = 0;
    SmoothNoise noise[partials];
    bool fresh = true;

public:
    /** Builds the lookup data ahead of time, away from the audio thread. */
    static void warmUp() { (void) structure (0, 0); (void) logs(); (void) WaveTables::get(); }
};
}
