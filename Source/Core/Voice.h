#pragma once
#include "Expression.h"
#include "Oscillators.h"
#include "Resonator.h"

namespace ondes
{
/** What every voice sees while rendering a chunk: smoothed values, raw values, global gestures. */
struct Context
{
    const float* p;   // smoothed (continuous + switch gates)
    const float* raw; // unsmoothed (choices, integers, logic)
    const GlobalExpression* g;
    double sr;
    int chunk; // nominal control chunk at this sample rate, <= kChunk
    int num (int id) const noexcept { return int (raw[id] + 0.5f); }
    bool on (int id) const noexcept { return raw[id] > 0.5f; }
};

enum class Src { none, lfo1, lfo2, ampEnv, timbreEnv, velocity, aftertouch, mpePressure, mpeTimbre, ribbon, wheel, random, key, expression, seq, count };
enum class Dst { none, pitch, pitchA, pitchB, levelA, levelB, levelC, balance, morph, fm, cutoff, filterRes, bodyRes, material, vibDepth, vibRate, pan, spectral, experimental, amplitude, count };

struct NoteStart
{
    int ch = 0, note = 60;
    float velocity = 0.8f;
    double fromPitch = 60;   // glide origin
    bool glide = false;
    float detune = 0, pan = 0, gain = 1; // unison placement
    ChannelState expr;
};

class Voice
{
public:
    void init (int index) noexcept { id = std::uint32_t (index + 1); }
    void reset() noexcept;

    void start (const NoteStart&, const Context&) noexcept;       // fades a sounding note first (no clicks)
    void retarget (int ch, int note, bool glide, const ChannelState&, const Context&) noexcept; // legato
    void keyUp (bool sustainPedal) noexcept;
    void release() noexcept;
    void setExpression (const ChannelState& c) noexcept { if (keyDown) expr = c; }
    void setPolyPressure (float v) noexcept { if (keyDown) { expr.pressure = v; expr.pressureSeen = true; } }

    /** Adds the direct sound to dry[2] and the resonator to wet[2]. */
    void render (const Context&, float* dryL, float* dryR, float* wetL, float* wetR, int n) noexcept;

    bool active() const noexcept { return isActive; }
    bool held() const noexcept { return keyDown || sustained; }
    bool matches (int c, int n) const noexcept { return isActive && keyDown && channel == c && note == n; }
    float level() const noexcept { return lastLevel; }
    double pitch() const noexcept { return lastPitch; }        // sounding pitch, all modulation included
    double glidePitch() const noexcept { return basePitch; }

    int channel = 0, note = 60;
    std::uint64_t age = 0;
    bool keyDown = false, sustained = false;

private:
    void begin (const NoteStart&, const Context&) noexcept;
    void startGlide (double from, double to, const Context&) noexcept;

    std::uint32_t id = 1, serial = 0;
    bool isActive = false, killing = false, pendingReleased = false, fresh = true;
    NoteStart pending, info;
    ChannelState expr;

    Adsr ampEnv, timbreEnv;
    PureOscillator oscA;
    HarmonicOscillator oscB;
    ModalResonator body;
    Vibrato vibrato;
    SmoothNoise unstable;
    Rng rng;

    double basePitch = 60, glideFrom = 60, glideTo = 60, glideT = 1, glideDur = 0.1;
    double hzA = 0, lastPitch = 60, lfoPos[2] {}, time = 0;
    double morphPos = 0, spectralPos = 0, jumpPos = 0;
    float random = 0, sBend = 0, sPress = 0, sTimb = 0, killGain = 1;
    float gDry[2] {}, gA[2] {}, gB[2] {}, gC[2] {}, gAmp = 0, strikeEnv = 0, strikeLp = 0, fbLp = 0, fbDc = 0, fbRing[kChunk] {};
    int fbPos = 0;
    float lastLevel = 0, bodyPeak = 0;
    double ic1[2] {}, ic2[2] {};
    float fLp = 1, fBp = 0, fHp = 0;
    int updateCount = 0;
};
}
