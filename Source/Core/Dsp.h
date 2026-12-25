#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#if defined(__SSE__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
 #include <xmmintrin.h>
 #define ONDES_HAS_SSE 1
#endif

namespace ondes
{
constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;
constexpr int kVoices = 8;
constexpr int kChunk = 64; // largest control chunk; the engine uses 16 samples per 48 kHz of sample rate

template <typename T> constexpr T clamp01 (T x) noexcept { return x < T (0) ? T (0) : (x > T (1) ? T (1) : x); }
template <typename T> constexpr T lerp (T a, T b, T t) noexcept { return a + (b - a) * t; }

inline double semisToRatio (double s) noexcept { return std::exp2 (s / 12.0); }
inline double noteToHz (double note) noexcept { return 440.0 * std::exp2 ((note - 69.0) / 12.0); }
inline float dbToGain (float db) noexcept { return db <= -59.9f ? 0.0f : std::pow (10.0f, db * 0.05f); }

/** One-pole coefficient for advancing a smoother by n samples in one go. */
inline float smoothCoef (double n, double seconds, double sr) noexcept
{
    return seconds <= 0.0 ? 1.0f : float (1.0 - std::exp (-n / (seconds * sr)));
}

/** Response curve: c = 0 is linear, positive reacts earlier (soft), negative later (hard). */
inline float curve (float x, float c) noexcept
{
    x = clamp01 (x);
    return std::abs (c) < 1.0e-3f ? x : std::pow (x, std::exp2 (-2.0f * c));
}

/** Transparent below 0.7, then bends smoothly towards an absolute ceiling of 1. */
inline float softClip (float x) noexcept
{
    constexpr float knee = 0.7f;
    const float a = std::abs (x);
    if (a <= knee) return x;
    const float y = knee + (1.0f - knee) * std::tanh ((a - knee) / (1.0f - knee));
    return x < 0 ? -y : y;
}

/** Sets flush-to-zero for the scope of the audio callback. */
class DenormalGuard
{
public:
    DenormalGuard() noexcept
    {
       #if ONDES_HAS_SSE
        saved = _mm_getcsr();
        _mm_setcsr (saved | 0x8040);
       #elif defined(__aarch64__) && ! defined(_MSC_VER)
        __asm__ __volatile__ ("mrs %0, fpcr" : "=r" (saved));
        const std::uint64_t v = saved | (std::uint64_t (1) << 24);
        __asm__ __volatile__ ("msr fpcr, %0" : : "r" (v));
       #endif
    }
    ~DenormalGuard() noexcept
    {
       #if ONDES_HAS_SSE
        _mm_setcsr (saved);
       #elif defined(__aarch64__) && ! defined(_MSC_VER)
        __asm__ __volatile__ ("msr fpcr, %0" : : "r" (saved));
       #endif
    }
    DenormalGuard (const DenormalGuard&) = delete;
    DenormalGuard& operator= (const DenormalGuard&) = delete;
private:
   #if ONDES_HAS_SSE
    unsigned int saved = 0;
   #else
    std::uint64_t saved = 0;
   #endif
};

/** xorshift32: tiny, deterministic and allocation-free. */
class Rng
{
public:
    explicit Rng (std::uint32_t seed = 0x9E3779B9u) noexcept : s (seed != 0 ? seed : 1u) {}
    std::uint32_t next() noexcept { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() noexcept { return float (next() >> 8) * (1.0f / 16777216.0f); }
    float bi() noexcept { return uni() * 2.0f - 1.0f; }
private:
    std::uint32_t s;
};

/** Stateless hash, used wherever a pattern has to repeat identically on every pass. */
inline float hash01 (std::uint32_t x) noexcept
{
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return float (x >> 8) * (1.0f / 16777216.0f);
}

/** Band-limited random curve in -1..1, advanced at control rate. */
class SmoothNoise
{
public:
    void seed (std::uint32_t s) noexcept { rng = Rng (s); a = rng.bi(); b = rng.bi(); t = 0; }
    float advance (double cycles) noexcept
    {
        t += cycles;
        while (t >= 1.0) { t -= 1.0; a = b; b = rng.bi(); }
        const float x = float (t);
        return lerp (a, b, x * x * (3.0f - 2.0f * x));
    }
private:
    Rng rng; float a = 0, b = 0; double t = 0;
};

// -------------------------------------------------------------------------------------------
// Oscillator maths. Phases are 32-bit integers: wrap-around is free, exact and never drifts.

inline std::uint32_t cyclesToPhase (double cycles) noexcept
{
    return std::uint32_t (std::int64_t (cycles * 4294967296.0));
}

/** sin(2*pi*phase), error below 5e-6 of full scale; branch-free so compilers vectorise it. */
inline float sinPhase (std::uint32_t phase) noexcept
{
    const float x = float (std::int32_t (phase)) * (1.0f / 2147483648.0f); // -1..1 = -pi..pi
    const float a = std::abs (x);
    const float y = 0.5f - std::abs (a - 0.5f); // fold to a quarter wave: 0..0.5
    const float y2 = y * y;
    const float s = y * (3.14159265f + y2 * (-5.16771278f + y2 * (2.55016404f + y2 * (-0.59926453f + y2 * 0.08214589f))));
    return x < 0.0f ? -s : s;
}

/** Procedurally computed, band-limited wavetables: one table per octave of harmonics. */
class WaveTables
{
public:
    static constexpr int size = 4096, levels = 10; // level k holds 2^k harmonics
    enum Shape { triangle, softSaw, softSquare, saw, numShapes };

    static const WaveTables& get() { static const WaveTables instance; return instance; }

    /** Harmonics are cross-faded between octave tables, so pitch sweeps never switch audibly. */
    struct Level { int lo, hi; float mix; };
    static Level levelFor (double hz, double sr) noexcept
    {
        const double l = std::log2 (std::max (1.0, 0.47 * sr / std::max (1.0, hz)));
        const int k = std::min (levels - 1, int (l));
        if (k == levels - 1) return { k, k, 0.0f };
        return { std::max (0, k - 1), k, k == 0 ? 0.0f : float (l - k) };
    }

    float read (Shape s, const Level& l, std::uint32_t ph) const noexcept
    {
        const float a = at (s, l.lo, ph);
        return l.lo == l.hi ? a : a + (at (s, l.hi, ph) - a) * l.mix;
    }

private:
    WaveTables();
    float at (int s, int level, std::uint32_t ph) const noexcept
    {
        const float* d = data.data() + (std::size_t (s) * levels + std::size_t (level)) * (size + 3) + 1;
        const auto i = ph >> 20;
        const float f = float (ph & 0xFFFFFu) * (1.0f / 1048576.0f);
        const float ym = d[int (i) - 1], y0 = d[i], y1 = d[i + 1], y2 = d[i + 2];
        const float c1 = 0.5f * (y1 - ym), c2 = ym - 2.5f * y0 + 2.0f * y1 - 0.5f * y2,
                    c3 = 0.5f * (y2 - ym) + 1.5f * (y0 - y1);
        return ((c3 * f + c2) * f + c1) * f + y0;
    }
    std::vector<float> data;
};

// -------------------------------------------------------------------------------------------
/** ADSR with a linear attack and exponential decay/release, evaluated per control chunk. */
class Adsr
{
public:
    enum class Stage { idle, attack, decay, sustain, release };
    void reset() noexcept { stage = Stage::idle; level = 0; }
    void noteOn (bool fromZero) noexcept { if (fromZero) level = 0; stage = Stage::attack; }
    void noteOff() noexcept { if (stage != Stage::idle) stage = Stage::release; }
    bool active() const noexcept { return stage != Stage::idle; }
    float value() const noexcept { return float (level); }

    float advance (int n, double sr, float a, float d, float s, float r) noexcept
    {
        switch (stage)
        {
            case Stage::idle: break;
            case Stage::attack:
                level += n / (std::max (0.001, double (a)) * sr);
                if (level >= 1.0) { level = 1.0; stage = Stage::decay; }
                break;
            case Stage::decay:
                level = s + (level - s) * std::exp (-4.0 * n / (d * sr));
                if (std::abs (level - s) < 1.0e-4) stage = Stage::sustain;
                break;
            case Stage::sustain:
                level += (s - level) * smoothCoef (n, 0.01, sr);
                break;
            case Stage::release:
                level *= std::exp (-5.0 * n / (r * sr));
                if (level < 3.0e-5) { level = 0; stage = Stage::idle; }
                break;
        }
        return float (level);
    }
private:
    Stage stage = Stage::idle;
    double level = 0;
};

enum class LfoShape { sine, triangle, saw, square, steps, smooth };

/** LFO waveform at an absolute position (in cycles). Random shapes hash the cycle number. */
inline float lfoValue (int shape, double cycles, std::uint32_t seed) noexcept
{
    const double fl = std::floor (cycles);
    const float t = float (cycles - fl);
    const auto k = std::uint32_t (std::int64_t (fl)) * 2654435761u + seed;
    switch (LfoShape (shape))
    {
        case LfoShape::sine:     return std::sin (float (kTwoPi) * t);
        case LfoShape::triangle: return t < 0.25f ? 4 * t : (t < 0.75f ? 2 - 4 * t : 4 * t - 4);
        case LfoShape::saw:      return 1 - 2 * t;
        case LfoShape::square:   return t < 0.5f ? 1.0f : -1.0f;
        case LfoShape::steps:    return hash01 (k) * 2 - 1;
        case LfoShape::smooth:
        {
            const float a = hash01 (k) * 2 - 1, b = hash01 (k + 2654435761u) * 2 - 1;
            return lerp (a, b, t * t * (3 - 2 * t));
        }
    }
    return 0;
}

/** Length of a tempo division in quarter notes: arp / sequencer / delay table. */
inline double divisionBeats (int i) noexcept
{
    constexpr double t[] = { 4, 2, 1, 0.5, 0.25, 0.125, 2.0 / 3, 1.0 / 3, 1.0 / 6, 1.5, 0.75 };
    return t[std::clamp (i, 0, 10)];
}
/** Length of an LFO cycle in quarter notes (index 0 = free running). */
inline double lfoBeats (int i) noexcept
{
    constexpr double t[] = { 0, 16, 8, 4, 2, 1, 0.5, 0.25, 2.0 / 3, 1.0 / 3, 1.5, 0.75 };
    return t[std::clamp (i, 0, 11)];
}
}
