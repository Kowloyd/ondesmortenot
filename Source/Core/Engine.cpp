#include "Engine.h"

namespace ondes
{
Engine::Engine()
{
    for (int i = 0; i < P::count; ++i) raw[i] = hostValue[i] = smooth[i] = paramInfo (i).def;
    HarmonicOscillator::warmUp();
    ModalResonator::warmUp();
}

void Engine::prepare (double sampleRate, int)
{
    sr = sampleRate;
    chunk = std::clamp (16 * int (std::lround (sr / 48000.0)), 16, kChunk);
    fx.prepare (sr);
    reset();
    prepared = true;
}

void Engine::reset() noexcept
{
    synth.reset(); ribbon.reset(); bus.reset(); fx.reset();
    arp.reset ([] (int, int) {}); seq.reset ([] (int, int) {});
    for (auto& c : channels) c = {};
    wheelT = timbreT = afterT = bendT = masterBend = pbNorm = 0; exprT = 1;
    global = {};
    for (int i = 0; i < 2; ++i) dcX[i] = dcY[i] = 0;
    snap = true; wasPlayTouch = false; busGate = 0; freeBeats = 0;
    wasArp = on (P::arOn); wasSeq = on (P::sqOn); wasHold = on (P::arHold);
    wasMidiMode = num (P::midiMode); wasVoiceMode = num (P::voiceMode); wasSeqPlay = num (P::sqPlay);
}

void Engine::allOff() noexcept
{
    arp.reset ([] (int, int) {}); seq.reset ([] (int, int) {});
    synth.setSustain (false);
    synth.releaseAll();
}

// ------------------------------------------------------------------------------- MIDI input
void Engine::handle (const MidiEvent& e) noexcept
{
    const int type = e.status & 0xF0, ch = e.status & 0x0F;
    midiTick.fetch_add (1, std::memory_order_relaxed);
    const bool isMpe = mpe();
    const int members = rpnMembers >= 0 ? rpnMembers : num (P::mpeMembers);
    // Lower zone: channel 1 is the master channel, the following channels carry one note each.
    const bool member = isMpe && ch >= 1 && ch <= members;
    if (isMpe && ch > members) return; // outside our zone
    const int noteCh = isMpe ? ch : 0; // standard MIDI: every channel plays the same instrument

    switch (type)
    {
        case 0x90:
            if (e.d2 > 0) { playNote (noteCh, e.d1, e.d2 / 127.0f); break; }
            [[fallthrough]];
        case 0x80: stopNote (noteCh, e.d1); break;
        case 0xA0: synth.polyPressure (noteCh, e.d1, e.d2 / 127.0f); break;
        case 0xB0: controller (ch, e.d1, e.d2); break;
        case 0xD0:
            if (member) { channels[ch].pressure = e.d1 / 127.0f; channels[ch].pressureSeen = true; synth.expressionChanged (ch, channels[ch]); }
            else afterT = e.d1 / 127.0f;
            break;
        case 0xE0:
        {
            const int v = (e.d1 | (e.d2 << 7)) - 8192;
            const float b = v >= 0 ? v / 8191.0f : v / 8192.0f;
            if (member) { channels[ch].bend = b; synth.expressionChanged (ch, channels[ch]); }
            else if (isMpe) masterBend = b;
            else pbNorm = b;
            break;
        }
        default: break;
    }
}

void Engine::controller (int ch, int n, int v) noexcept
{
    const float x = v / 127.0f;
    const bool isMpe = mpe();
    const int members = rpnMembers >= 0 ? rpnMembers : num (P::mpeMembers);
    const bool member = isMpe && ch >= 1 && ch <= members;
    auto& c = channels[ch];

    // Registered parameters: pitch bend sensitivity (0) and the MPE configuration message (6)
    if (n == 101) { c.rpnMsb = v; return; }
    if (n == 100) { c.rpnLsb = v; return; }
    if (n == 6 && c.rpnMsb == 0)
    {
        if (c.rpnLsb == 0 && member) { rpnBend = std::clamp (v, 1, 96); return; }
        if (c.rpnLsb == 6 && isMpe && ch == 0) { rpnMembers = std::clamp (v, 1, 15); allOff(); return; }
        if (c.rpnLsb == 0) return;
    }
    if (n == 120) { synth.reset(); arp.reset ([] (int, int) {}); seq.reset ([] (int, int) {}); return; }
    if (n >= 123) { allOff(); return; }
    if (n == 121) { wheelT = timbreT = afterT = masterBend = pbNorm = 0; exprT = 1; sustainChanged (false); for (auto& k : channels) k.bend = k.pressure = k.timbre = 0; return; }

    if (member && n == 74) // third MPE dimension, fixed by the specification
    {
        c.timbre = x; synth.expressionChanged (ch, c); return;
    }

    // MIDI Learn has priority over the default assignments
    const int learn = learnParam.load (std::memory_order_acquire);
    if (learn >= 0)
    {
        for (auto& s : cc) if (s.param.load() == learn) s.param.store (-1);
        cc[std::size_t (n)].lo.store (0); cc[std::size_t (n)].hi.store (1); cc[std::size_t (n)].shape.store (0);
        cc[std::size_t (n)].param.store (learn);
        lastBoundCc.store (n);
        learnParam.store (-1, std::memory_order_release);
    }
    const auto& slot = cc[std::size_t (n)];
    if (const int id = slot.param.load (std::memory_order_acquire); id >= 0 && id < P::count)
    {
        const float norm = lerp (slot.lo.load(), slot.hi.load(), curve (x, slot.shape.load()));
        pushCcMove (id, clamp01 (norm));
        return;
    }
    if (n == num (P::ccVib))       wheelT = x;
    else if (n == num (P::ccExpr)) exprT = x;
    else if (n == num (P::ccTimb)) timbreT = x;
    else if (n == num (P::ccSus))  sustainChanged (v >= 64);
}

namespace
{
/** Same normalised <-> real mapping as juce::NormalisableRange::setSkewForCentre. */
float fromNormalised (const ParamInfo& i, float x) noexcept
{
    if (i.kind == ParamKind::Bool) return x >= 0.5f ? 1.0f : 0.0f;
    if (i.kind != ParamKind::Float) return std::nearbyint (lerp (i.min, i.max, x)); // ties to even, like juce::roundToInt
    if (i.centre != 0) x = std::pow (x, std::log ((i.centre - i.min) / (i.max - i.min)) / std::log (0.5f));
    return lerp (i.min, i.max, x);
}
}

void Engine::pushCcMove (int id, float norm) noexcept
{
    raw[id] = fromNormalised (paramInfo (id), norm); // audible at once, independent of the message thread
    const auto w = ringW.load (std::memory_order_relaxed);
    if (w - ringR.load (std::memory_order_acquire) >= ring.size()) return;
    ring[w % ring.size()] = { id, norm };
    ringW.store (w + 1, std::memory_order_release);
}

bool Engine::popCcMove (CcMove& m) noexcept
{
    const auto r = ringR.load (std::memory_order_relaxed);
    if (r == ringW.load (std::memory_order_acquire)) return false;
    m = ring[r % ring.size()];
    ringR.store (r + 1, std::memory_order_release);
    return true;
}

void Engine::sustainChanged (bool down) noexcept { synth.setSustain (down); }

void Engine::playNote (int ch, int note, float vel) noexcept
{
    if (seqTakesKeys()) seq.noteOn (ch, note, vel, hostRuns && num (P::sqClock) == 0);
    else if (on (P::arOn)) arp.noteOn (ch, note, vel, arpSettings(), hostRuns && on (P::arSync));
    else synthOn (ch, note, vel);
}

void Engine::stopNote (int ch, int note) noexcept
{
    if (seqTakesKeys()) seq.noteOff (ch, note);
    else if (on (P::arOn)) arp.noteOff (ch, note, on (P::arHold));
    else synthOff (ch, note);
}

void Engine::synthOn (int ch, int note, float vel) noexcept { synth.noteOn (ch, note, vel, channels[ch], ctx); }
void Engine::synthOff (int ch, int note) noexcept { synth.noteOff (ch, note, ctx); }

// ------------------------------------------------------------------------------- control
void Engine::watchSwitches() noexcept
{
    if (membersSeen != num (P::mpeMembers)) { membersSeen = num (P::mpeMembers); rpnMembers = -1; }
    if (bendSeen != num (P::mpeBend)) { bendSeen = num (P::mpeBend); rpnBend = -1; }
    if (wasMidiMode != num (P::midiMode) || wasVoiceMode != num (P::voiceMode))
    {
        if (wasMidiMode != num (P::midiMode)) { for (auto& c : channels) c = {}; masterBend = pbNorm = timbreT = afterT = wheelT = 0; }
        wasMidiMode = num (P::midiMode); wasVoiceMode = num (P::voiceMode);
        allOff();
    }
    const auto off = [this] (int c, int n) { synthOff (c, n); };
    if (wasArp != on (P::arOn)) { wasArp = on (P::arOn); arp.reset (off); synth.releaseAll(); }
    if (wasSeq != on (P::sqOn) || wasSeqPlay != num (P::sqPlay))
    {
        wasSeq = on (P::sqOn); wasSeqPlay = num (P::sqPlay);
        seq.reset (off); seq.clock.restart(); arp.reset (off); synth.releaseAll(); global.seqMod = 0;
    }
    if (wasHold != on (P::arHold)) { wasHold = on (P::arHold); arp.holdChanged (wasHold); }

    const bool playTouch = num (P::rbUse) == 1 && (on (P::rbTouch) || (on (P::rbHold) && wasPlayTouch));
    if (playTouch != wasPlayTouch)
    {
        wasPlayTouch = playTouch;
        if (playTouch) { ribbon.land (ribbonInput()); global.ribbonSemis = RibbonEngine::target (ribbonInput()); ribbonNote = num (P::rbBase); synthOn (kRibbonCh, ribbonNote, 0.8f); }
        else synthOff (kRibbonCh, ribbonNote);
    }
    if (panicRequest.exchange (false, std::memory_order_acquire)) { allOff(); synth.reset(); bus.reset(); fx.reset(); wheelT = timbreT = afterT = masterBend = pbNorm = 0; exprT = 1; }
}

RibbonEngine::Input Engine::ribbonInput() const noexcept
{
    RibbonEngine::Input r;
    const bool pb = on (P::rbFromPB) && ! mpe();
    r.position = std::clamp (raw[P::rbPos] + (pb ? pbNorm : 0.0f), -1.0f, 1.0f);
    r.touched = on (P::rbTouch) || (pb && std::abs (pbNorm) > 0.002f) || on (P::rbHold);
    r.range = raw[P::rbRange];
    r.quant = num (P::rbQuant); r.scale = num (P::rbScale); r.root = num (P::rbRoot);
    r.reference = num (P::rbUse) == 1 ? double (num (P::rbBase)) : synth.lastNote();
    r.glide = raw[P::rbGlide]; r.ret = raw[P::rbReturn];
    r.vibDepth = raw[P::rbVibDepth] + (on (P::rbFromMW) ? global.wheel * raw[P::wheelVib] : 0.0f);
    r.vibRate = raw[P::rbVibRate]; r.vibShape = raw[P::rbVibShape];
    return r;
}

void Engine::smoothParams (int n) noexcept
{
    const float k = snap ? 1.0f : smoothCoef (n, 0.007, sr);
    for (int i = 0; i < P::count; ++i) smooth[i] += (raw[i] - smooth[i]) * k;
}

void Engine::runClocks() noexcept
{
    const double beat = transport.bpm / (60.0 * sr);
    const auto sOn = [this] (int c, int n, float v) { synthOn (c, n, v); };
    const auto sOff = [this] (int c, int n) { synthOff (c, n); };

    if (on (P::arOn))
    {
        const double len = divisionBeats (num (P::arRate));
        const bool lock = hostRuns && on (P::arSync);
        const double speed = on (P::arSync) ? beat : raw[P::tempo] / (60.0 * sr);
        arp.clock.prepare (speed / len, raw[P::arSwing], lock, transport.ppq / len);
        arp.tick (arpSettings(), sOn, sOff);
    }
    if (on (P::sqOn))
    {
        const bool host = num (P::sqClock) == 0, free = num (P::sqPlay) == 1;
        const double len = divisionBeats (num (P::sqRate));
        const double speed = host ? beat : raw[P::tempo] / (60.0 * sr);
        const bool lock = host && hostRuns;
        seq.clock.prepare (speed / len, raw[P::sqSwing], lock, transport.ppq / len);
        const bool stopped = free && host && transport.hasHost && ! transport.playing;
        const StepSequencer::Settings s { num (P::sqLen), num (P::sqDir), num (P::sqRoot), raw[P::sqRand], free && ! stopped };
        constexpr int stride = P::s2On - P::s1On;
        seq.tick (s, [this] (int i) { const int b = P::s1On + i * stride; return StepSequencer::Step { on (b), int (std::lround (raw[b + 1])), raw[b + 2], raw[b + 3], raw[b + 4] }; },
                  sOn, sOff, [this] (float m) { global.seqMod = m; });
    }
}

int Engine::renderLimit (int n) const noexcept
{
    n = std::min (n, chunk);
    if (on (P::arOn)) n = std::min (n, arp.samplesUntilEvent());
    if (on (P::sqOn)) n = std::min (n, seq.samplesUntilEvent());
    return std::max (1, n);
}

// ------------------------------------------------------------------------------- audio
void Engine::renderChunk (float* outL, float* outR, int n) noexcept
{
    smoothParams (n);
    auto& g = global;
    const float fast = snap ? 1.0f : smoothCoef (n, 0.004, sr);
    const float slow = snap ? 1.0f : smoothCoef (n, raw[P::presSmooth] * 0.001, sr);
    const bool isMpe = mpe();
    const bool pbToRibbon = on (P::rbFromPB) && ! isMpe;
    bendT = isMpe ? masterBend * raw[P::mpeMaster] : (pbToRibbon ? 0.0f : pbNorm * raw[P::stdBend]);
    g.mpe = isMpe;
    g.bendSemis += (bendT - g.bendSemis) * fast;
    g.wheel += (curve (wheelT, raw[P::ctlCurve]) - g.wheel) * slow;
    g.expression += (curve (exprT, raw[P::ctlCurve]) - g.expression) * slow;
    g.timbre += (curve (timbreT, raw[P::timbCurve]) - g.timbre) * slow;
    g.aftertouch += (curve (afterT, raw[P::presCurve]) - g.aftertouch) * slow;
    g.tuneSemis = 0.01 * smooth[P::masterTune];

    const auto rb = ribbonInput();
    g.ribbonSemis = ribbon.advance (rb, n, sr);
    g.ribbonVib = ribbon.vibrato (rb);
    g.ribbonPos = std::clamp (g.ribbonSemis / std::max (1.0f, rb.range), -1.0f, 1.0f);
    const float voiceWheel = g.wheel;
    if (on (P::rbFromMW)) g.wheel = 0; // the wheel now belongs to the ribbon

    const int mode = num (P::opMode), route = num (P::resRoute);
    g.gateDry += ((mode != 2 ? 1.0f : 0.0f) - g.gateDry) * fast;
    g.gateB += ((mode != 0 ? 1.0f : 0.0f) - g.gateB) * fast;
    g.gateC += ((mode >= 2 && route != 1 ? 1.0f : 0.0f) - g.gateC) * fast;
    busGate += ((mode >= 2 && route != 0 && on (P::cOn) ? 1.0f : 0.0f) - busGate) * fast;
    if (g.gateB < 1.0e-5f) g.gateB = 0;
    if (g.gateC < 1.0e-5f) g.gateC = 0;

    // Resolve tempo-synced LFO rates once; voices then only see Hz.
    const double dt = n / sr;
    for (int i = 0; i < 2; ++i)
    {
        const int off = i * (P::l2Shape - P::l1Shape);
        const double beats = lfoBeats (num (P::l1Sync + off));
        if (beats > 0) smooth[P::l1Rate + off] = float (transport.bpm / 60.0 / beats);
        if (beats > 0 && hostRuns) g.lfoPos[i] = transport.ppq / beats;
        else g.lfoPos[i] += dt * smooth[P::l1Rate + off];
    }
    g.vibPhase += dt * smooth[P::vRate];
    g.vibPhase -= std::floor (g.vibPhase);

    float dL[kChunk] {}, dR[kChunk] {}, wL[kChunk] {}, wR[kChunk] {};
    // A muted dry path must still feed the bus resonator, so voices always deliver it when the bus is on.
    const float dryGate = g.gateDry;
    if (busGate > 1.0e-4f) g.gateDry = 1;
    synth.render (ctx, dL, dR, wL, wR, n);
    g.gateDry = dryGate;
    g.wheel = voiceWheel;

    if (busGate > 1.0e-4f)
    {
        if (busCount <= 0 || ! bus.isReady())
        {
            busCount = std::max (1, int (0.0012 * sr / chunk));
            bus.update ({ num (P::cModel), smooth[P::cMaterial], smooth[P::cReso], smooth[P::cDamp], smooth[P::cDecay], smooth[P::cSize], noteToHz (smooth[P::busNote]) }, sr);
        }
        --busCount;
        float in[kChunk], zero[kChunk] {}, bl[kChunk] {}, br[kChunk] {};
        for (int i = 0; i < n; ++i) in[i] = 1.6f * (dL[i] + dR[i]);
        bus.render (in, zero, bl, br, n);
        const float m = busGate * smooth[P::busMix], direct = dryGate * (1 - 0.5f * m);
        for (int i = 0; i < n; ++i) { dL[i] = dL[i] * direct + bl[i] * m * 0.6f; dR[i] = dR[i] * direct + br[i] * m * 0.6f; }
    }
    else if (bus.isReady()) bus.reset();

    for (int i = 0; i < n; ++i) { outL[i] = 0.55f * (dL[i] + wL[i]); outR[i] = 0.55f * (dR[i] + wR[i]); }
    fx.process (outL, outR, n, smooth, raw, transport.bpm);

    const float vol = dbToGain (smooth[P::masterVol]) * 1.6f;
    const double hp = std::exp (-kTwoPi * 8.0 / sr);
    bool bad = false;
    for (int c = 0; c < 2; ++c)
    {
        float* d = c == 0 ? outL : outR;
        for (int i = 0; i < n; ++i)
        {
            const double x = d[i];
            dcY[c] = x - dcX[c] + hp * dcY[c]; dcX[c] = x;
            d[i] = softClip (float (dcY[c]) * vol);
            bad = bad || ! (std::abs (d[i]) <= 1.0f); // also true for NaN
        }
    }
    if (bad) // last line of defence: never let a broken state reach the speakers or persist
    {
        std::fill_n (outL, n, 0.0f); std::fill_n (outR, n, 0.0f);
        synth.reset(); bus.reset(); fx.reset(); ribbon.reset();
        for (int i = 0; i < 2; ++i) dcX[i] = dcY[i] = 0;
        global = {}; snap = true;
        return;
    }
    snap = false;
}

void Engine::process (float* left, float* right, int n, const MidiEvent* ev, int numEvents, const Transport& t) noexcept
{
    if (! prepared) { std::fill_n (left, n, 0.0f); if (right != nullptr) std::fill_n (right, n, 0.0f); return; }
    const DenormalGuard guard;
    transport = t;
    hostRuns = t.hasHost && t.playing;
    if (! t.hasHost || t.bpm < 1) transport.bpm = raw[P::tempo];
    if (rpnBend >= 0) raw[P::mpeBend] = float (rpnBend);
    ctx = { smooth, raw, &global, sr, chunk };
    if (snap) smoothParams (1);

    float pkL = 0, pkR = 0;
    int e = 0;
    for (int pos = 0; pos < n;)
    {
        watchSwitches();
        for (; e < numEvents && ev[e].pos <= pos; ++e) handle (ev[e]);
        runClocks();
        int m = renderLimit (n - pos);
        if (e < numEvents) m = std::min (m, std::max (1, ev[e].pos - pos));
        float l[kChunk], r[kChunk];
        renderChunk (l, r, m);
        for (int i = 0; i < m; ++i)
        {
            pkL = std::max (pkL, std::abs (l[i])); pkR = std::max (pkR, std::abs (r[i]));
            if (right != nullptr) { left[pos + i] = l[i]; right[pos + i] = r[i]; }
            else left[pos + i] = 0.5f * (l[i] + r[i]);
        }
        if (on (P::arOn)) arp.clock.advance (m);
        if (on (P::sqOn)) seq.clock.advance (m);
        transport.ppq += m * transport.bpm / (60.0 * sr);
        pos += m;
    }
    for (; e < numEvents; ++e) handle (ev[e]);

    const float fall = float (std::exp (-n / (0.25 * sr)));
    meterL.store (std::max (pkL, meterL.load() * fall)); meterR.store (std::max (pkR, meterR.load() * fall));
    ribbonPitch.store (global.ribbonSemis); ribbonShown.store (global.ribbonPos);
    seqStep.store (on (P::sqOn) ? seq.currentStep() : -1);
    int held = 0;
    for (int i = 0; i < kVoices; ++i)
    {
        const auto& v = synth.voices[std::size_t (i)];
        held += v.active() && v.keyDown;
        voiceLevel[std::size_t (i)].store (v.active() ? v.level() : 0.0f);
        voicePitch[std::size_t (i)].store (v.active() ? float (v.pitch()) : 0.0f);
    }
    heldVoices.store (held);
}
}
