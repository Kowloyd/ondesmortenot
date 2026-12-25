#pragma once
#include "Dsp.h"

namespace ondes
{
/** ENGINE C - bank of 24 modal resonators (complex rotators, unconditionally stable while |r| < 1). */
class ModalResonator
{
public:
    static constexpr int modes = 24;
    enum Model { metal, glass, diffuseur };
    struct Settings { int model; float material, reso, damp, decay, size; double hz; };

    void reset() noexcept
    {
        for (int k = 0; k < modes; ++k) re[k] = im[k] = 0;
        ready = false;
    }

    /** Recomputes all mode coefficients. Call every few control chunks. */
    void update (const Settings& s, double sr) noexcept
    {
        const auto& sh = shapes()[std::size_t (std::clamp (s.model, 0, 2))];
        const float mat = clamp01 (s.material), size = clamp01 (s.size);
        const float hf = 0.03f + 0.9f * s.damp * s.damp;
        for (int k = 0; k < modes; ++k)
        {
            const auto& m = sh[std::size_t (k)];
            // Material stretches the partials (stiffness) and brightens them; Size moves the fixed body modes.
            const double ratio = m.body ? m.ratio : m.ratio * (1.0 + m.stretch * (mat - 0.4) * 0.12);
            const double hz = m.body ? m.ratio * 210.0 * std::exp2 (1.6 * (0.5 - size)) : s.hz * ratio;
            const float rel = float (std::max (0.0, hz / std::max (20.0, s.hz) - 1.0));
            const float t60 = std::max (0.02f, s.decay * m.decay / (1.0f + hf * rel));
            const double r = std::exp (-6.9078 / (double (t60) * sr));
            const double w = kTwoPi * hz / sr;
            const float room = clamp01 (float ((0.46 * sr - hz) / (0.05 * sr)));
            c[k] = float (r * std::cos (w));
            d[k] = float (r * std::sin (w));
            const float tilt = std::exp ((mat - 0.5f) * 1.5f * std::log1p (rel));
            const float g = m.gain * tilt * room * (m.body ? 0.35f + 0.9f * size : 1.0f);
            const double loss = 1.0 - r;
            drive[k] = float (loss * std::pow (loss, -0.22 * s.reso)) * g * 1.7f;
            hit[k] = g * 0.42f;
            pl[k] = 1.0f - 0.5f * (m.pan + 1.0f); pr[k] = 0.5f * (m.pan + 1.0f);
        }
        ready = true;
    }
    bool isReady() const noexcept { return ready; }

    /** in: sustained excitation, strike: impulsive excitation. Adds to l/r, returns the block peak. */
    float render (const float* in, const float* strike, float* l, float* r, int n) noexcept
    {
        float peak = 0;
        for (int i = 0; i < n; ++i)
        {
            const float x = in[i], h = strike[i];
            float y[modes];
            for (int k = 0; k < modes; ++k)
            {
                const float a = re[k] * c[k] - im[k] * d[k] + x * drive[k] + h * hit[k];
                im[k] = re[k] * d[k] + im[k] * c[k];
                re[k] = a;
                y[k] = im[k];
            }
            float sl = 0, sr = 0;
            for (int k = 0; k < modes; ++k) { sl += y[k] * pl[k]; sr += y[k] * pr[k]; }
            sl = limit (sl * 1.3f); sr = limit (sr * 1.3f);
            l[i] += sl; r[i] += sr;
            peak = std::max (peak, std::abs (sl) + std::abs (sr));
        }
        return peak;
    }

    static void warmUp() { (void) shapes(); }

private:
    struct Mode { double ratio; float gain, decay, pan, stretch; bool body; };
    using Shape = std::array<Mode, modes>;

    static float limit (float x) noexcept // unity slope, absolute ceiling 1.6
    {
        const float a = std::abs (x);
        return a < 0.8f ? x : (x < 0 ? -1.0f : 1.0f) * (0.8f + 0.8f * (1.0f - 1.0f / (1.0f + (a - 0.8f) / 0.8f)));
    }

    static const std::array<Shape, 3>& shapes() noexcept
    {
        static const auto t = []
        {
            std::array<Shape, 3> s {};
            // Metal: gong/plate-like ratios around a playable fundamental, high partials die at different speeds.
            constexpr double mr[20] = { 1, 1.506, 2.0, 2.44, 2.756, 3.41, 4.07, 4.72, 5.404, 6.12, 6.86, 7.73,
                                        8.933, 9.74, 10.9, 12.1, 13.34, 14.8, 16.4, 18.6 };
            // Glass: flexural wine-glass ratios, each split into a slowly beating pair.
            constexpr double gr[10] = { 1, 2.0, 2.32, 4.25, 6.63, 9.38, 12.22, 15.4, 18.9, 22.6 };
            for (int k = 0; k < 20; ++k)
            {
                const auto i = std::size_t (k);
                const float alt = (k & 1) ? 1.0f : -1.0f, h = hash01 (std::uint32_t (k + 11));
                s[0][i] = { mr[k], (k == 0 ? 1.0f : 0.72f / std::pow (float (k), 0.55f)), 0.55f + 0.9f * h, k == 0 ? 0.0f : alt * (0.3f + 0.5f * h), k == 0 ? 0.0f : 1.0f, false };
                const int g = k / 2;
                s[1][i] = { gr[g] * (1.0 + ((k & 1) ? 0.0011 : -0.0011) * (g + 1)), 0.62f / std::pow (float (g + 1), 0.9f),
                            1.5f / (1.0f + 0.12f * g), alt * (g == 0 ? 0.35f : 0.7f), g == 0 ? 0.0f : 0.55f, false };
                // Diffuseur: harmonic string pairs, wide and beating, as on a Palme's sympathetic strings.
                const double hr = g + 1;
                s[2][i] = { hr * (1.0 + ((k & 1) ? 0.0019 : -0.0013) * (1 + 0.35 * g)), 0.7f / std::pow (float (g + 1), 0.62f),
                            1.15f - 0.35f * h, alt * (0.45f + 0.5f * h), g == 0 ? 0.0f : 0.12f * float (g), false };
            }
            constexpr double body[4] = { 0.62, 1.0, 1.73, 2.61 };
            constexpr float bodyGain[3] = { 0.16f, 0.07f, 0.26f };
            for (int m = 0; m < 3; ++m)
                for (int k = 0; k < 4; ++k)
                    s[std::size_t (m)][std::size_t (20 + k)] = { body[k], bodyGain[m] / (1.0f + 0.4f * k), 0.16f, (k & 1) ? 0.4f : -0.4f, 0.0f, true };
            return s;
        }();
        return t;
    }

    float re[modes] {}, im[modes] {}, c[modes] {}, d[modes] {}, drive[modes] {}, hit[modes] {}, pl[modes] {}, pr[modes] {};
    bool ready = false;
};
}
