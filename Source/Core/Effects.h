#pragma once
#include "Dsp.h"
#include "Params.h"

namespace ondes
{
/** Fractional delay line on memory allocated once in prepare(). */
class DelayLine
{
public:
    void prepare (int maxSamples) { int s = 1; while (s < maxSamples + 4) s <<= 1; buf.assign (std::size_t (s), 0.0f); mask = s - 1; w = 0; }
    void clear() noexcept { std::fill (buf.begin(), buf.end(), 0.0f); }
    void push (float x) noexcept { buf[std::size_t (w)] = x; w = (w + 1) & mask; }
    float tap (int d) const noexcept { return buf[std::size_t ((w - d) & mask)]; } // d >= 1
    float read (double d) const noexcept
    {
        const int i = int (d); const float f = float (d - i);
        const float ym = tap (std::max (1, i - 1)), y0 = tap (i), y1 = tap (i + 1), y2 = tap (i + 2);
        const float c1 = 0.5f * (y1 - ym), c2 = ym - 2.5f * y0 + 2.0f * y1 - 0.5f * y2, c3 = 0.5f * (y2 - ym) + 1.5f * (y0 - y1);
        return ((c3 * f + c2) * f + c1) * f + y0;
    }
    int capacity() const noexcept { return mask - 3; }
private:
    std::vector<float> buf; int mask = 0, w = 0;
};

/** tanh saturation with first-order antiderivative anti-aliasing. */
class Saturation
{
public:
    void reset() noexcept { x1[0] = x1[1] = 0; }
    void process (float* l, float* r, int n, float drive, float mix) noexcept
    {
        const double g = std::pow (10.0, 1.7 * drive), comp = 1.0 / std::pow (g, 0.62), bias = 0.12 * drive;
        for (int c = 0; c < 2; ++c)
        {
            float* d = c == 0 ? l : r;
            for (int i = 0; i < n; ++i)
            {
                const double x = d[i] * g + bias, dx = x - x1[c];
                const double y = std::abs (dx) > 1.0e-4 ? (F (x) - F (x1[c])) / dx : std::tanh (0.5 * (x + x1[c]));
                x1[c] = x;
                d[i] = lerp (d[i], float ((y - std::tanh (bias)) * comp), mix);
            }
        }
    }
private:
    static double F (double x) noexcept { const double a = std::abs (x); return a + std::log1p (std::exp (-2 * a)) - 0.69314718056; }
    double x1[2] {};
};

class Chorus
{
public:
    void prepare (double sr) { for (auto& d : line) { d.prepare (int (0.05 * sr)); } ph = 0; }
    void reset() noexcept { for (auto& d : line) d.clear(); }
    void process (float* l, float* r, int n, double sr, float rate, float depth, float mix) noexcept
    {
        const double inc = rate / sr, base = 0.013 * sr, dep = depth * 0.0045 * sr / std::max (1.0, std::sqrt (double (rate)));
        for (int i = 0; i < n; ++i)
        {
            line[0].push (l[i]); line[1].push (r[i]);
            const auto m = [&] (double off, double k) { return float (std::sin (kTwoPi * (ph * k + off))); };
            const float a = line[0].read (base + dep * (0.7 * m (0, 1) + 0.3 * m (0.3, 1.71)));
            const float b = line[1].read (base * 1.17 + dep * (0.7 * m (0.5, 1) + 0.3 * m (0.81, 1.71)));
            const float c = line[0].read (base * 1.6 + dep * 0.8 * m (0.25, 0.63)), d = line[1].read (base * 1.7 + dep * 0.8 * m (0.75, 0.63));
            l[i] = l[i] * (1 - 0.4f * mix) + mix * 0.62f * (a + 0.6f * d);
            r[i] = r[i] * (1 - 0.4f * mix) + mix * 0.62f * (b + 0.6f * c);
            ph += inc; if (ph >= 100.0) ph -= 100.0; // 1.71 and 0.63 are whole over 100 cycles
        }
    }
private:
    DelayLine line[2]; double ph = 0;
};

class StereoDelay
{
public:
    void prepare (double sr) { for (auto& d : line) d.prepare (int (6.1 * sr)); time = 0; }
    void reset() noexcept { for (auto& d : line) d.clear(); lp[0] = lp[1] = hp[0] = hp[1] = 0; time = 0; }
    void process (float* l, float* r, int n, double sr, double seconds, float fb, float mix, float send, bool pingPong) noexcept
    {
        const double target = std::clamp (seconds * sr, 32.0, double (line[0].capacity() - 4));
        if (time <= 0) time = target;
        const double k = 1.0 - std::exp (-1.0 / (0.09 * sr));
        const float lpK = float (1 - std::exp (-kTwoPi * 5200.0 / sr)), hpK = float (1 - std::exp (-kTwoPi * 110.0 / sr));
        for (int i = 0; i < n; ++i)
        {
            time += (target - time) * k;       // tape-style: time changes glide in pitch, never click
            ping += ((pingPong ? 1.0f : 0.0f) - ping) * float (k);
            float y[2] = { line[0].read (time), line[1].read (time) };
            float f[2];
            for (int c = 0; c < 2; ++c)
            {
                lp[c] += (y[c] - lp[c]) * lpK;
                hp[c] += (lp[c] - hp[c]) * hpK;
                f[c] = fb * (lp[c] - hp[c]);
            }
            const float inL = l[i] * send, inR = r[i] * send, mono = 0.5f * (inL + inR);
            line[0].push (softClip (lerp (inL, 2 * mono, ping) + lerp (f[0], f[1], ping)));
            line[1].push (softClip (lerp (inR, 0.0f, ping) + lerp (f[1], f[0], ping)));
            l[i] += y[0] * mix; r[i] += y[1] * mix;
        }
    }
private:
    DelayLine line[2]; double time = 0; float lp[2] {}, hp[2] {}, ping = 1;
};

/** Eight-line feedback delay network with input diffusion: Room, Hall, Infinite and Freeze. */
class Reverb
{
public:
    struct Settings { int mode; float size, decay, damp, width, mix, freeze, send; };

    void prepare (double sr)
    {
        for (int i = 0; i < 8; ++i) line[i].prepare (int (base[i] * 0.001 * 2.4 * sr) + 64);
        for (int i = 0; i < 4; ++i) { diff[i][0].prepare (int (0.02 * sr)); diff[i][1].prepare (int (0.02 * sr)); }
        pre[0].prepare (int (0.06 * sr)); pre[1].prepare (int (0.06 * sr));
        reset();
    }
    void reset() noexcept
    {
        for (auto& d : line) d.clear();
        for (auto& p : diff) { p[0].clear(); p[1].clear(); }
        pre[0].clear(); pre[1].clear();
        std::fill (std::begin (lp), std::end (lp), 0.0f); scale = -1;
    }
    void process (float* l, float* r, int n, double sr, const Settings& s) noexcept
    {
        static constexpr double lo[] = { 0.30, 0.75, 1.15 }, hi[] = { 0.85, 1.70, 2.25 };
        const double want = lerp (lo[s.mode], hi[s.mode], double (s.size));
        if (scale < 0) scale = want;
        const double seconds = s.mode == 0 ? s.decay * 0.45 : (s.mode == 1 ? s.decay : s.decay * 6.0 + 10.0);
        const double k = 1.0 - std::exp (-1.0 / (0.25 * sr));
        const float hold = clamp01 (s.freeze);
        const bool frozen = hold > 0.995f;
        float g[8], damp[8];
        double depth = (s.mode == 2 ? 0.00045 : 0.00025) * sr * (1 - hold);
        for (int i = 0; i < 8; ++i)
        {
            g[i] = lerp (float (std::pow (10.0, -3.0 * base[i] * 0.001 * scale / seconds)), 1.0f, hold);
            const double hz = std::min (0.45 * sr, 15000.0 * std::exp2 (-4.2 * s.damp) * (s.mode == 2 ? 1.3 : 1.0));
            damp[i] = lerp (float (1 - std::exp (-kTwoPi * hz / sr)), 1.0f, hold);
        }
        const double predelay = (s.mode == 0 ? 0.004 : (s.mode == 1 ? 0.018 : 0.03)) * sr;
        const float input = s.send * (1 - hold) * 0.5f;
        for (int i = 0; i < n; ++i)
        {
            if (! frozen) scale += (want - scale) * k;
            phase += 0.31 / sr; if (phase >= 1) phase -= 1;
            pre[0].push (l[i] * input); pre[1].push (r[i] * input);
            float a = pre[0].tap (int (predelay) + 1), b = pre[1].tap (int (predelay) + 1);
            for (int q = 0; q < 4; ++q)
            {
                const int d = int (apMs[q] * 0.001 * sr) + 1;
                a = allpass (diff[q][0], a, d); b = allpass (diff[q][1], b, int (d * 1.07) + 1);
            }
            float x[8], sum = 0;
            for (int q = 0; q < 8; ++q)
            {
                const double len = base[q] * 0.001 * scale * sr;
                float y;
                if (frozen) y = line[q].tap (int (len)); // whole-sample taps: the frozen loop is lossless
                else y = line[q].read (len + depth * (1 + std::sin (kTwoPi * (phase * (1 + q * 0.13) + q * 0.125))));
                lp[q] += (y - lp[q]) * damp[q];
                x[q] = lp[q] * g[q];
                sum += x[q];
            }
            const float wl = x[0] - x[2] + x[4] - x[6] + 0.5f * (x[1] - x[5]), wr = x[1] - x[3] + x[5] - x[7] + 0.5f * (x[2] - x[4]);
            sum *= 0.25f; // Householder matrix: orthogonal, so energy never grows
            for (int q = 0; q < 8; ++q) line[q].push (guard (x[q] - sum + ((q & 1) ? b : a)));
            const float mid = 0.5f * (wl + wr), side = 0.5f * (wl - wr) * s.width;
            l[i] = l[i] * (1 - 0.6f * s.mix) + (mid + side) * s.mix * 1.15f;
            r[i] = r[i] * (1 - 0.6f * s.mix) + (mid - side) * s.mix * 1.15f;
        }
    }
private:
    static float guard (float x) noexcept { return std::clamp (x, -4.0f, 4.0f); }
    static float allpass (DelayLine& d, float x, int len) noexcept { const float y = d.tap (len), v = x - 0.62f * y; d.push (v); return y + 0.62f * v; }
    static constexpr double base[8] = { 29.71, 34.13, 39.43, 43.07, 49.79, 56.93, 63.41, 71.89 };
    static constexpr double apMs[4] = { 4.77, 3.59, 12.73, 9.31 };
    DelayLine line[8], diff[4][2], pre[2];
    float lp[8] {}; double scale = -1, phase = 0;
};

/** The whole effects chain. Every bypass is a cross-fade; gates arrive already smoothed. */
class Effects
{
public:
    void prepare (double rate) { sr = rate; sat.reset(); chorus.prepare (sr); delay.prepare (sr); reverb.prepare (sr); }
    void reset() noexcept { sat.reset(); chorus.reset(); delay.reset(); reverb.reset(); }

    void process (float* l, float* r, int n, const float* p, const float* raw, double bpm) noexcept
    {
        const float all = p[P::fxOn];
        const float s = all * p[P::satOn], c = all * p[P::choOn], d = all * p[P::dlyOn], v = all * p[P::revOn], w = all * p[P::widOn];
        if (s > 1.0e-4f) sat.process (l, r, n, p[P::satDrive], s * p[P::satMix]); else sat.reset();
        if (c > 1.0e-4f) chorus.process (l, r, n, sr, p[P::choRate], p[P::choDepth], c * p[P::choMix]);
        if (d > 1.0e-4f || delayTail > 0)
        {
            const double t = raw[P::dlySync] > 0.5f ? divisionBeats (int (raw[P::dlyDiv] + 0.5f)) * 60.0 / bpm : double (raw[P::dlyTime]);
            delay.process (l, r, n, sr, t, p[P::dlyFb] * d, d * p[P::dlyMix], d, raw[P::dlyPing] > 0.5f);
            delayTail = d > 1.0e-4f ? int (6.2 * sr) : delayTail - n; // keep running muted until the line is empty
        }
        if (v > 1.0e-4f || reverbTail > 0)
        {
            reverb.process (l, r, n, sr, { int (raw[P::revMode] + 0.5f), p[P::revSize], p[P::revDecay] * (v > 1.0e-4f ? 1.0f : 0.05f), p[P::revDamp], p[P::revWidth], v * p[P::revMix],
                                           p[P::revFreeze] * (v > 1.0e-4f ? 1.0f : 0.0f), v });
            reverbTail = v > 1.0e-4f ? int (2.0 * sr) : reverbTail - n;
        }
        if (w > 1.0e-4f)
        {
            const float width = lerp (1.0f, p[P::widAmt], w), pos = p[P::widPos] * w;
            const float gl = std::min (1.0f, 1 - pos), gr = std::min (1.0f, 1 + pos), norm = 1.0f / std::max (1.0f, 0.5f + 0.5f * width);
            for (int i = 0; i < n; ++i)
            {
                const float mid = 0.5f * (l[i] + r[i]), side = 0.5f * (l[i] - r[i]) * width;
                l[i] = (mid + side) * norm * gl; r[i] = (mid - side) * norm * gr;
            }
        }
    }
private:
    double sr = 48000; int delayTail = 0, reverbTail = 0;
    Saturation sat; Chorus chorus; StereoDelay delay; Reverb reverb;
};
}
