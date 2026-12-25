#include "Voice.h"

namespace ondes
{
void Voice::reset() noexcept
{
    isActive = killing = keyDown = sustained = false;
    ampEnv.reset(); timbreEnv.reset(); body.reset();
    ic1[0] = ic1[1] = ic2[0] = ic2[1] = 0;
    strikeEnv = strikeLp = fbLp = fbDc = 0;
    std::fill (std::begin (fbRing), std::end (fbRing), 0.0f);
    lastLevel = bodyPeak = 0; gAmp = 0; killGain = 1;
}

void Voice::start (const NoteStart& s, const Context& c) noexcept
{
    channel = s.ch; note = s.note; keyDown = true; sustained = false; expr = s.expr;
    if (isActive) { pending = s; pendingReleased = false; killing = true; return; }
    begin (s, c);
}

void Voice::begin (const NoteStart& s, const Context& c) noexcept
{
    reset();
    info = s; channel = s.ch; note = s.note;
    isActive = fresh = true; keyDown = true;
    const std::uint32_t seed = (++serial) * 7919u + id * 104729u;
    rng = Rng (seed);
    random = rng.bi();
    vibrato.start (seed);
    unstable.seed (seed ^ 0x5bd1e995u);
    ampEnv.noteOn (true); timbreEnv.noteOn (true);
    oscA.start (c.p[P::aPhase], 0.31f);
    oscB.start (seed);
    basePitch = glideTo = s.note; glideT = 1;
    if (s.glide) startGlide (s.fromPitch, s.note, c);
    expr = s.expr;
    sBend = expr.bend; sPress = expr.pressure; sTimb = expr.timbre;
    strikeEnv = 1; time = 0; updateCount = 0;
    morphPos = 0; spectralPos = 0.125 * id; jumpPos = 0;
    for (int i = 0; i < 2; ++i) lfoPos[i] = 0;
}

void Voice::startGlide (double from, double to, const Context& c) noexcept
{
    glideFrom = from; glideTo = to; basePitch = from; glideT = 0;
    glideDur = std::max (0.001, double (c.raw[P::gTime]));
    if (c.num (P::gMode) == 1) glideDur = std::max (0.001, glideDur * std::abs (to - from) / 12.0);
}

void Voice::retarget (int ch, int n, bool glide, const ChannelState& e, const Context& c) noexcept
{
    if (killing) { pending.ch = ch; pending.note = n; pending.expr = e; pendingReleased = false; }
    channel = ch; note = n; info.note = n; info.ch = ch; expr = e; keyDown = true; sustained = false;
    // A few milliseconds even without glide: a legato pitch step must not click.
    if (glide) startGlide (basePitch, n, c);
    else { glideFrom = basePitch; glideTo = n; glideT = 0; glideDur = 0.004; }
}

void Voice::keyUp (bool pedal) noexcept
{
    keyDown = false; // from here on the note's own expression is frozen: the channel may be reused
    if (pedal) sustained = true; else release();
}

void Voice::release() noexcept
{
    keyDown = sustained = false;
    if (killing) pendingReleased = true;
    else { ampEnv.noteOff(); timbreEnv.noteOff(); }
}

void Voice::render (const Context& c, float* dryL, float* dryR, float* wetL, float* wetR, int n) noexcept
{
    if (! isActive) return;
    const float* p = c.p;
    const auto& g = *c.g;
    const double sr = c.sr;
    const float inv = 1.0f / n;
    time += n / sr;

    // ---- expression ------------------------------------------------------------------------
    const bool isMpe = g.mpe && channel < 16;
    const float ks = smoothCoef (n, p[P::presSmooth] * 0.001, sr);
    sBend += (expr.bend - sBend) * smoothCoef (n, 0.003, sr);
    sPress += (expr.pressure - sPress) * ks;
    sTimb += (expr.timbre - sTimb) * ks;
    const float press = curve (sPress, p[P::presCurve]);
    const float timb = isMpe ? curve (sTimb, p[P::timbCurve]) : 0.0f;
    const float after = std::max (g.aftertouch, isMpe ? 0.0f : press);
    const float vel = curve (info.velocity, p[P::velCurve]);
    const int atTarget = c.num (P::atTarget);
    const float gesture = isMpe ? std::max (press, g.wheel) : std::max (g.wheel, after);

    // ---- envelopes and LFOs ----------------------------------------------------------------
    const float atk = p[P::aA] * (1 - 0.85f * p[P::velAtk] * vel);
    const float env = ampEnv.advance (n, sr, atk, p[P::aD], p[P::aS], p[P::aR]);
    const float tenv = timbreEnv.advance (n, sr, p[P::tA], p[P::tD], p[P::tS], p[P::tR]);
    float lfo[2];
    for (int i = 0; i < 2; ++i)
    {
        const int off = i * (P::l2Shape - P::l1Shape);
        double pos = g.lfoPos[i];
        if (c.on (P::l1Trig + off))
        {
            lfoPos[i] += n / sr * p[P::l1Rate + off]; // rate already resolved to Hz when synced
            pos = lfoPos[i];
        }
        const float fadeIn = p[P::l1Fade + off] < 0.01f ? 1.0f : clamp01 (float (time / p[P::l1Fade + off]));
        lfo[i] = fadeIn * lfoValue (c.num (P::l1Shape + off), pos, c.on (P::l1Trig + off) ? id * 977u + serial * 31u + std::uint32_t (i) : std::uint32_t (i) * 71u);
    }

    // ---- modulation matrix -----------------------------------------------------------------
    float mod[int (Dst::count)] {};
    for (int r = 0; r < 8; ++r)
    {
        const int base = P::m1Src + r * (P::m2Src - P::m1Src);
        const int src = c.num (base), dst = c.num (base + 1);
        const float amt = p[base + 2];
        if (src == 0 || dst == 0 || amt == 0) continue;
        float v = 0; bool bipolar = false;
        switch (Src (src))
        {
            case Src::lfo1:        v = lfo[0]; bipolar = true; break;
            case Src::lfo2:        v = lfo[1]; bipolar = true; break;
            case Src::ampEnv:      v = env; break;
            case Src::timbreEnv:   v = tenv; break;
            case Src::velocity:    v = vel; break;
            case Src::aftertouch:  v = after; break;
            case Src::mpePressure: v = isMpe ? press : 0.0f; break;
            case Src::mpeTimbre:   v = timb; break;
            case Src::ribbon:      v = g.ribbonPos; bipolar = true; break;
            case Src::wheel:       v = g.wheel; break;
            case Src::random:      v = random; bipolar = true; break;
            case Src::key:         v = std::clamp ((note - 60) / 36.0f, -1.0f, 1.0f); bipolar = true; break;
            case Src::expression:  v = g.expression; break;
            case Src::seq:         v = g.seqMod; break;
            default: break;
        }
        const int pol = c.num (base + 3);
        if (pol == 1 && bipolar) v = v * 0.5f + 0.5f;
        if (pol == 2 && ! bipolar) v = v * 2 - 1;
        mod[dst] += v * amt;
    }
    const auto m = [&mod] (Dst d) { return mod[int (d)]; };

    // ---- experimental modules ----------------------------------------------------------------
    const float ex = m (Dst::experimental);
    const float morphAmt = p[P::xmOn] * clamp01 (p[P::xmAmt] + ex);
    const float specAmt = clamp01 (p[P::xsOn] * clamp01 (p[P::xsAmt] + ex) + std::max (0.0f, m (Dst::spectral)));
    const float instAmt = p[P::xiOn] * clamp01 (p[P::xiAmt] + ex);
    const float fbAmt = p[P::xfOn] * clamp01 (p[P::xfAmt] + ex);
    morphPos += n * p[P::xmRate] / sr;
    spectralPos += n * p[P::xsRate] / sr;
    spectralPos -= std::floor (spectralPos);
    jumpPos += n * p[P::xiRate] / sr;
    const float wob = unstable.advance (n * p[P::xiRate] / sr);
    const float jump = p[P::xiJump] * (hash01 (std::uint32_t (jumpPos) * 40503u + serial * 911u + id) * 2 - 1);
    const float instab = instAmt * instAmt * (0.9f * wob + 2.5f * jump);

    // ---- pitch -------------------------------------------------------------------------------
    if (glideT < 1)
    {
        glideT = std::min (1.0, glideT + n / (glideDur * sr));
        basePitch = glideFrom + (glideTo - glideFrom) * std::pow (glideT, std::exp2 (1.6 * p[P::gCurve]));
        if (glideT >= 1) basePitch = glideTo;
    }
    const float depth = std::max (0.0f, p[P::vDepth] + g.wheel * p[P::wheelVib] + 100.0f * m (Dst::vibDepth));
    const float vib = vibrato.advance (n, sr, p, c.num (P::vType), c.on (P::vGlobal), g.vibPhase, depth, 1.5f * m (Dst::vibRate), gesture);
    double pitch = basePitch + g.tuneSemis + g.bendSemis + vib + instab + info.detune + 12.0 * m (Dst::pitch);
    if (isMpe) pitch += sBend * c.raw[P::mpeBend];
    if (channel == kRibbonCh || c.num (P::rbUse) == 0) pitch += g.ribbonSemis + g.ribbonVib;
    pitch = std::clamp (pitch, -20.0, 150.0);
    lastPitch = pitch;

    // ---- timbre controller routing -------------------------------------------------------------
    float t = timb + g.timbre;
    if (! isMpe && atTarget != 1) t += after;
    t = std::min (t, 1.5f) * p[P::timbAmt];
    const int tt = c.num (P::timbTarget);
    const float tMorph = (tt == 0 || tt == 3) ? t : 0.0f, tFilt = (tt == 1 || tt == 3) ? t : 0.0f, tRes = (tt >= 2) ? t : 0.0f;

    // ---- level ---------------------------------------------------------------------------------
    float loud = lerp (1.0f, vel, p[P::velAmt]) * lerp (0.0f, 1.0f, g.expression) * info.gain;
    if (isMpe) { if (expr.pressureSeen) loud *= lerp (1.0f, press, p[P::presAmt]); }
    else if (atTarget != 0) loud *= 1 + 0.8f * p[P::presAmt] * after;
    loud *= std::clamp (1 + m (Dst::amplitude), 0.0f, 2.0f);
    const float ampTarget = env * loud;

    if (killing)
    {
        killGain -= float (n / (0.004 * sr));
        if (killGain <= 0)
        {
            const auto next = pending; const bool rel = pendingReleased; const bool ped = sustained;
            begin (next, c);
            if (rel) release(); else if (ped) { keyDown = false; sustained = true; }
            return;
        }
    }
    const float killNow = killing ? clamp01 (killGain) : 1.0f;

    // ---- sources ---------------------------------------------------------------------------------
    const auto panGains = [&] (float pan, float gain, float* now, float* to)
    {
        const float a = (std::clamp (pan, -1.0f, 1.0f) + 1) * 0.25f * float (kPi);
        to[0] = gain * std::cos (a) * 1.41421f; to[1] = gain * std::sin (a) * 1.41421f;
        if (fresh) { now[0] = to[0]; now[1] = to[1]; }
    };
    const float pan = info.pan + m (Dst::pan);
    float tA[2], tB[2], tC[2];
    const float oscBal = std::min (1.0f, 1 - p[P::balance]), resBal = std::min (1.0f, 1 + p[P::balance]);
    panGains (p[P::aPan] + pan, 0.5f * p[P::aOn] * p[P::aLevel] * std::clamp (1 + m (Dst::levelA), 0.0f, 2.0f), gA, tA);
    panGains (p[P::bPan] + pan, 0.5f * p[P::bOn] * g.gateB * p[P::bLevel] * std::clamp (1 + m (Dst::levelB), 0.0f, 2.0f), gB, tB);
    panGains (p[P::cPan] + pan, 0.62f * p[P::cOn] * g.gateC * p[P::cLevel] * resBal * std::clamp (1 + m (Dst::levelC), 0.0f, 2.0f), gC, tC);

    float mixL[kChunk] {}, mixR[kChunk] {};
    const auto addSource = [&] (const float* l, const float* r, float* now, const float* to)
    {
        const float dl = (to[0] - now[0]) * inv, dr = (to[1] - now[1]) * inv;
        for (int i = 0; i < n; ++i) { mixL[i] += l[i] * (now[0] + dl * (i + 1)); mixR[i] += r[i] * (now[1] + dr * (i + 1)); }
        now[0] = to[0]; now[1] = to[1];
    };

    const double pA = pitch + 12 * c.num (P::aOct) + p[P::aTune] + 0.01 * p[P::aFine] + 12.0 * m (Dst::pitchA);
    const double newHzA = std::min (noteToHz (pA), 0.45 * sr);
    if (fresh) hzA = newHzA;
    const bool sounding = env > 0 || gAmp > 0;
    if (sounding && gA[0] + gA[1] + tA[0] + tA[1] > 1.0e-6f)
    {
        float l[kChunk] {}, r[kChunk] {};
        oscA.render (l, r, n, hzA, newHzA, sr, { c.num (P::aWave), p[P::aDetune], p[P::aPW], p + P::aH1 });
        addSource (l, r, gA, tA);
    }
    else { gA[0] = tA[0]; gA[1] = tA[1]; }
    hzA = newHzA;

    if (sounding && gB[0] + gB[1] + tB[0] + tB[1] > 1.0e-6f)
    {
        float l[kChunk] {}, r[kChunk] {};
        const double hz = noteToHz (pitch + 12 * c.num (P::bOct) + p[P::bTune] + 12.0 * m (Dst::pitchB));
        const float sweep = clamp01 (p[P::xmTarget] + 0.5f * p[P::xmSweep] * std::sin (float (kTwoPi * (morphPos - std::floor (morphPos)))));
        HarmonicOscillator::Settings s;
        s.amount = p[P::bAmount]; s.balance = p[P::bBalance] + m (Dst::balance);
        s.morph = lerp (clamp01 (p[P::bMorph] + tMorph + m (Dst::morph)), sweep, morphAmt);
        s.fmAmount = clamp01 (p[P::bFmAmt] + m (Dst::fm)); s.fmRate = p[P::bFmRate];
        s.shape = p[P::bShape]; s.detune = p[P::bDetune]; s.move = p[P::bMove];
        s.moveAmt = specAmt; s.movePhase = float (spectralPos); s.moveWidth = p[P::xsWidth]; s.movePos = p[P::xsPos];
        s.harmonicNoise = instAmt * p[P::xiHarm];
        oscB.render (l, r, n, std::min (hz, 0.45 * sr), sr, s);
        addSource (l, r, gB, tB);
    }
    else { gB[0] = tB[0]; gB[1] = tB[1]; }

    // ---- filter (topology-preserving state variable, double precision) -----------------------------
    {
        const double oct = 5.0 * (p[P::fEnv] * tenv + m (Dst::cutoff)) + 3.5 * tFilt + p[P::fKey] * (pitch - 60) / 12.0
                         + 1.5 * instAmt * p[P::xiHarm] * wob;
        const double fc = std::clamp (p[P::fCut] * std::exp2 (oct), 16.0, 0.45 * sr);
        const double k = 2.0 - 1.9 * clamp01 (p[P::fRes] + m (Dst::filterRes));
        const double gg = std::tan (kPi * fc / sr), a1 = 1.0 / (1.0 + gg * (gg + k)), a2 = gg * a1, a3 = gg * a2;
        const int type = c.num (P::fType);
        const float kf = fresh ? 1.0f : smoothCoef (n, 0.008, sr);
        fLp += ((type == 0) - fLp) * kf; fBp += ((type == 1) - fBp) * kf; fHp += ((type == 2) - fHp) * kf;
        for (int chn = 0; chn < 2; ++chn)
        {
            float* x = chn == 0 ? mixL : mixR;
            double s1 = ic1[chn], s2 = ic2[chn];
            for (int i = 0; i < n; ++i)
            {
                const double v3 = x[i] - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
                s1 = 2 * v1 - s1; s2 = 2 * v2 - s2;
                x[i] = float (fLp * v2 + fBp * v1 * k + fHp * (x[i] - k * v1 - v2));
            }
            ic1[chn] = s1; ic2[chn] = s2;
        }
    }

    // ---- amplifier -----------------------------------------------------------------------------------
    const float ampEnd = ampTarget * killNow, dAmp = (ampEnd - gAmp) * inv;
    const float dryTo = g.gateDry * oscBal;
    if (fresh) gDry[0] = dryTo;
    const float dDry = (dryTo - gDry[0]) * inv;
    float exciter[kChunk];
    float peak = 0;
    for (int i = 0; i < n; ++i)
    {
        const float a = gAmp + dAmp * (i + 1);
        mixL[i] *= a; mixR[i] *= a;
        exciter[i] = 0.5f * (mixL[i] + mixR[i]);
        const float o = gDry[0] + dDry * (i + 1);
        dryL[i] += mixL[i] * o; dryR[i] += mixR[i] * o;
        peak = std::max (peak, std::abs (exciter[i]));
    }
    gDry[0] = dryTo; gAmp = ampEnd;

    // ---- engine C --------------------------------------------------------------------------------------
    if (gC[0] + gC[1] + tC[0] + tC[1] > 1.0e-6f)
    {
        if (updateCount <= 0 || ! body.isReady())
        {
            updateCount = std::max (1, int (0.0012 * sr / c.chunk));
            const double hz = noteToHz (std::clamp (pitch + 12 * c.num (P::cOct) + p[P::cTune], 5.0, 140.0));
            body.update ({ c.num (P::cModel), clamp01 (p[P::cMaterial] + m (Dst::material) + 0.3f * instAmt * p[P::xiHarm] * wob),
                           clamp01 (p[P::cReso] + m (Dst::bodyRes) + tRes), p[P::cDamp],
                           p[P::cDecay] * std::exp2 (1.5f * (tRes + m (Dst::bodyRes))), p[P::cSize], hz }, sr);
        }
        --updateCount;
        const float bow = clamp01 (p[P::cExcite]), hitGain = (1 - bow) * loud * 0.55f;
        const float hitDecay = float (std::exp (-1.0 / ((0.0008 + 0.004 * (1 - p[P::cMaterial])) * sr)));
        const float hitLp = float (1 - std::exp (-kTwoPi * std::min (0.4 * sr, 700.0 * std::exp2 (4.5 * p[P::cMaterial])) / sr));
        const float noiseNorm = float (std::sqrt (sr / 48000.0));
        const float fbHeld = held() ? 1.0f : env, fbGain = fbAmt * 1.6f * fbHeld;
        const float fbDrive = 1.0f + 9.0f * p[P::xfDrive];
        const float fbK = float (1 - std::exp (-kTwoPi * std::min (0.4 * sr, 180.0 * std::exp2 (6.0 * p[P::xfTone])) / sr));
        const float dcK = float (1 - std::exp (-kTwoPi * 25.0 / sr));
        float in[kChunk], hit[kChunk], l[kChunk] {}, r[kChunk] {};
        for (int i = 0; i < n; ++i)
        {
            const float white = rng.bi() * noiseNorm;
            strikeLp += (white * strikeEnv - strikeLp) * hitLp;
            hit[i] = (strikeLp + 0.05f * strikeEnv) * hitGain;
            strikeEnv *= hitDecay;
            // Feedback: tone filter, DC removal, tanh. The bounded signal feeds a stable linear bank,
            // so the loop can sing on its own but can never run away.
            fbLp += (fbRing[(fbPos + i + kChunk - c.chunk) % kChunk] - fbLp) * fbK; // a fixed 1/3 ms old
            fbDc += (fbLp - fbDc) * dcK;
            in[i] = bow * (exciter[i] * 2.2f + 0.10f * white * (gAmp)) + fbGain * std::tanh (fbDrive * (fbLp - fbDc));
        }
        bodyPeak = body.render (in, hit, l, r, n);
        for (int i = 0; i < n; ++i) fbRing[(fbPos + i) % kChunk] = 0.5f * (l[i] + r[i]);
        fbPos = (fbPos + n) % kChunk;
        const float wet = p[P::cMix];
        const float dl = (tC[0] - gC[0]) * inv, dr = (tC[1] - gC[1]) * inv;
        for (int i = 0; i < n; ++i)
        {
            const float direct = (1 - wet) * exciter[i];
            const float kl = (gC[0] + dl * (i + 1)) * killNow, kr = (gC[1] + dr * (i + 1)) * killNow;
            wetL[i] += (l[i] * wet + direct) * kl;
            wetR[i] += (r[i] * wet + direct) * kr;
        }
        bodyPeak *= std::max (tC[0], tC[1]);
    }
    else bodyPeak = 0;
    gC[0] = tC[0]; gC[1] = tC[1];

    lastLevel = std::max (std::max (peak, bodyPeak), lastLevel * float (std::exp (-n / (0.05 * sr))));
    fresh = false;
    if (! ampEnv.active() && bodyPeak < 1.0e-4f) reset();
}
}
