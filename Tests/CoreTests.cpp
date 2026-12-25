// ONDES core test-suite. Plain C++20, no framework and no JUCE: runs anywhere a compiler exists.
#include "Engine.h"
#include "FactoryPresets.h"
#include <chrono>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <new>
#include <string>

// ---- allocation tracker: proves that the audio callback never touches the heap ------------------
static std::atomic<bool> gTrack { false };
static std::atomic<int> gAllocs { 0 };
void* operator new (std::size_t n) { if (gTrack) ++gAllocs; if (void* p = std::malloc (n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[] (std::size_t n) { return operator new (n); }
void operator delete (void* p) noexcept { if (gTrack) ++gAllocs; std::free (p); }
void operator delete[] (void* p) noexcept { operator delete (p); }
void operator delete (void* p, std::size_t) noexcept { operator delete (p); }
void operator delete[] (void* p, std::size_t) noexcept { operator delete (p); }

using namespace ondes;
static int failures = 0, checks = 0;
#define CHECK(cond, ...) do { ++checks; if (! (cond)) { ++failures; std::printf ("    FAIL %s:%d  %s  ", __FILE__, __LINE__, #cond); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (false)

struct Rig
{
    Engine e; double sr = 48000; int block = 256;
    std::vector<float> L, R; std::vector<MidiEvent> q; Transport t;
    explicit Rig (double rate = 48000) : sr (rate) { plain(); e.prepare (sr, 512); }
    void set (int id, float v) { e.setParam (id, v); }
    /** A dry, static patch: sine/triangle without modulation, so measurements are clean. */
    void plain()
    {
        for (int i = 0; i < P::count; ++i) set (i, paramInfo (i).def);
        set (P::opMode, 0); set (P::aWave, 0); set (P::vDepth, 0); set (P::vDrift, 0); set (P::fCut, 20000); set (P::fEnv, 0);
        set (P::revOn, 0); set (P::aA, 0.002f); set (P::aS, 1); set (P::aR, 0.05f); set (P::velAmt, 0); set (P::rbGlide, 0);
    }
    void midi (int status, int d1, int d2 = 0, int at = 0) { q.push_back ({ at, std::uint8_t (status), std::uint8_t (d1), std::uint8_t (d2) }); }
    void on (int n, int v = 100, int ch = 0) { midi (0x90 | ch, n, v); }
    void off (int n, int ch = 0) { midi (0x80 | ch, n, 0); }
    void bend (int ch, double norm) { const int v = std::clamp (int (std::lround (8192 + norm * 8192)), 0, 16383); midi (0xE0 | ch, v & 127, v >> 7); }
    void run (double seconds)
    {
        const int n = int (seconds * sr); L.assign (std::size_t (n), 0); R = L;
        for (int p = 0; p < n; p += block)
        {
            const int m = std::min (block, n - p);
            e.process (L.data() + p, R.data() + p, m, q.data(), int (q.size()), t);
            q.clear();
            if (t.playing) t.ppq += m * t.bpm / (60 * sr);
        }
    }
    double peak() const { double p = 0; for (float x : L) p = std::max (p, double (std::abs (x))); return p; }
    double rms() const { double s = 0; for (float x : L) s += double (x) * x; return std::sqrt (s / double (std::max<std::size_t> (1, L.size()))); }
    /** Fundamental from interpolated zero crossings over the last render. */
    double hz() const
    {
        double first = -1, last = -1; int c = 0;
        for (std::size_t i = 1; i < L.size(); ++i)
            if (L[i - 1] < 0 && L[i] >= 0) { last = double (i) - L[i] / (L[i] - L[i - 1]); if (first < 0) first = last; else ++c; }
        return c > 0 ? c * sr / (last - first) : 0;
    }
    double maxStep() const { double m = 0; for (std::size_t i = 1; i < L.size(); ++i) m = std::max (m, double (std::abs (L[i] - L[i - 1]))); return m; }
    int voices() const { return e.getSynth().activeCount(); }
    /** Pitch of the voice sounding on a MIDI channel (0 = standard). */
    double pitch (int ch) const { for (auto& v : e.getSynth().voices) if (v.active() && v.keyDown && v.channel == ch) return v.pitch(); return -1; }
    const Voice* voice (int note) const { for (auto& v : e.getSynth().voices) if (v.active() && v.keyDown && v.note == note) return &v; return nullptr; }
};
static double cents (double a, double b) { return 1200 * std::log2 (a / b); }

static void fft (std::vector<std::complex<double>>& a)
{
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) { std::size_t b = n >> 1; for (; j & b; b >>= 1) j ^= b; j ^= b; if (i < j) std::swap (a[i], a[j]); }
    for (std::size_t len = 2; len <= n; len <<= 1)
        for (std::size_t i = 0; i < n; i += len)
            for (std::size_t k = 0; k < len / 2; ++k)
            { const auto w = std::polar (1.0, -kTwoPi * double (k) / double (len)); const auto u = a[i + k], v = a[i + k + len / 2] * w; a[i + k] = u + v; a[i + k + len / 2] = u - v; }
}

/** Level of everything that is not a harmonic of `bin`, in dB relative to the total. */
static double inharmonicDb (const std::vector<float>& x, int bin)
{
    std::vector<std::complex<double>> a (x.begin(), x.end()); fft (a);
    double all = 0, bad = 0;
    for (std::size_t i = 1; i < a.size() / 2; ++i) { const double p = std::norm (a[i]); all += p; if (i % std::size_t (bin) != 0) bad += p; }
    return 10 * std::log10 (bad / all + 1e-20);
}

static void testOscillators()
{
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (int w = 0; w < 6; ++w)
            for (int bin : { 187, 1123, 2741 }) // 48k: 274 Hz, 1.6 kHz, 4 kHz
            {
                PureOscillator o; o.start (0, 0);
                const float h[8] = { 1, .5f, .4f, .3f, .3f, .2f, .2f, .2f };
                std::vector<float> l (32768), r (32768);
                const double hz = bin * sr / 32768;
                for (int p = 0; p < 32768; p += 16) o.render (l.data() + p, r.data() + p, 16, hz, hz, sr, { w, 0, .3f, h });
                const double db = inharmonicDb (l, bin);
                CHECK (db < -75, "wave %d sr %.0f hz %.0f aliasing %.1f dB", w, sr, hz, db);
                float pk = 0; for (float x : l) pk = std::max (pk, std::abs (x));
                CHECK (pk > 0.2f && pk < 1.7f, "wave %d peak %.2f", w, pk);
            }
    for (int bin : { 187, 1123, 2741 }) // engine B, with heavy FM at an integer ratio
    {
        HarmonicOscillator o; o.start (3);
        HarmonicOscillator::Settings s {}; s.amount = 1; s.morph = .25f; s.fmAmount = 1; s.fmRate = 2;
        std::vector<float> l (32768 + 4096), r (l.size());
        for (std::size_t p = 0; p < l.size(); p += 16) o.render (l.data() + p, r.data() + p, 16, bin * 48000.0 / 32768, 48000, s);
        l.erase (l.begin(), l.begin() + 4096);
        const double db = inharmonicDb (l, bin);
        CHECK (db < -60, "engine B aliasing %.1f dB", db);
    }
    Rig g; g.on (69); g.run (.1); g.run (1); // tuning
    CHECK (std::abs (cents (g.hz(), 440)) < 0.1, "A4 = %.4f Hz", g.hz());
    Rig low (192000); low.on (24); low.run (.2); low.run (2);
    CHECK (std::abs (cents (low.hz(), noteToHz (24))) < 0.2, "C1 at 192k = %.4f Hz", low.hz());
}

static void testAllocation()
{
    Rig g;
    for (int i = 0; i < 8; ++i) g.on (48 + i * 3);
    g.run (.1);
    CHECK (g.voices() == 8, "%d voices", g.voices());
    for (int i = 0; i < 8; ++i) CHECK (g.voice (48 + i * 3) != nullptr && std::abs (g.voice (48 + i * 3)->pitch() - (48 + i * 3)) < 0.01, "independent pitch %d", i);
    g.on (90); g.run (.05); // steal oldest (48)
    CHECK (g.voices() == 8 && g.voice (48) == nullptr && g.voice (90) != nullptr, "oldest stolen");
    g.set (P::stealMode, 2); g.on (91); g.run (.05); // keep bass (51 is oldest *and* lowest)
    CHECK (g.voice (51) != nullptr && g.voice (54) == nullptr && g.voice (91) != nullptr, "bass kept");
    for (int n = 0; n < 128; ++n) g.off (n);
    g.run (1);
    CHECK (g.voices() == 0, "all released, %d left", g.voices());

    // stealing and retriggering at full tilt must not click: compare with the largest legal slope
    Rig c; for (int i = 0; i < 8; ++i) c.on (60 + i);
    c.run (.3); const double calm = c.maxStep();
    for (int k = 0; k < 40; ++k) { c.on (60 + k % 12); c.run (.02); CHECK (c.maxStep() < calm * 2.0 + .02, "click while stealing %.3f vs %.3f", c.maxStep(), calm); }

    Rig m; m.set (P::voiceMode, 1);
    m.on (60); m.run (.05); m.on (67); m.run (.05);
    CHECK (m.voices() == 1 && std::abs (m.pitch (0) - 67) < .01, "mono last-note, pitch %.2f", m.pitch (0));
    m.off (67); m.run (.05); CHECK (std::abs (m.pitch (0) - 60) < .01, "mono returns to held note");
    m.off (60); m.run (.5); CHECK (m.voices() == 0, "mono release");

    Rig u; u.set (P::voiceMode, 2); u.set (P::uniVoices, 6); u.set (P::uniDetune, 30); u.on (60); u.run (.05);
    CHECK (u.voices() == 6, "unison voices %d", u.voices());
    double lo = 1e9, hi = 0; for (auto& v : u.e.getSynth().voices) if (v.active()) { lo = std::min (lo, v.pitch()); hi = std::max (hi, v.pitch()); }
    CHECK (std::abs (hi - lo - .6) < .01, "unison width %.3f", hi - lo);
    Rng rng (42); Rig f; // fuzz: no stuck notes whatever the order
    for (int mode = 0; mode < 3; ++mode)
    {
        f.set (P::voiceMode, float (mode));
        for (int i = 0; i < 1500; ++i) { const int n = 36 + int (rng.next() % 50); if (rng.next() & 1) f.on (n); else f.off (n); if (i % 7 == 0) f.midi (0xB0, 64, (rng.next() & 1) ? 127 : 0); if (i % 5 == 0) f.run (.003); }
        f.midi (0xB0, 64, 0); for (int n = 0; n < 128; ++n) f.off (n);
        f.run (1); CHECK (f.voices() == 0, "stuck notes in mode %d: %d", mode, f.voices());
    }
}

static void testMpe()
{
    Rig g; g.set (P::midiMode, 1); g.set (P::presAmt, 1); g.set (P::timbAmt, 1); g.run (.01);
    g.bend (1, 0); g.bend (2, 0); g.on (60, 100, 1); g.on (64, 100, 2); g.run (.05);
    g.bend (1, 1.0 / 48); g.bend (2, -7.0 / 48); g.run (.1);
    CHECK (std::abs (g.pitch (1) - 61) < .01, "ch2 bend %.3f", g.pitch (1));
    CHECK (std::abs (g.pitch (2) - 57) < .01, "ch3 bend %.3f", g.pitch (2));
    g.bend (0, 1); g.run (.1); // master bend is global, +-2 st, on top of the per-note bends
    CHECK (std::abs (g.pitch (1) - 63) < .01 && std::abs (g.pitch (2) - 59) < .01, "master bend %.3f %.3f", g.pitch (1), g.pitch (2));
    g.bend (0, 0);
    // the ribbon is a second global surface and leaves the per-note offsets alone
    g.set (P::rbPos, .5f); g.set (P::rbTouch, 1); g.run (.3);
    CHECK (std::abs (g.pitch (1) - 67) < .02 && std::abs (g.pitch (2) - 63) < .02, "ribbon over MPE %.3f %.3f", g.pitch (1), g.pitch (2));

    Rig p; p.set (P::midiMode, 1); p.set (P::presAmt, 1); p.on (60, 100, 1); p.on (64, 100, 2);
    p.midi (0xD1, 127); p.midi (0xD2, 127); p.run (.2);
    const auto lv = [&] (int n) { return p.voice (n)->level(); };
    const float a0 = lv (60), b0 = lv (64);
    p.midi (0xD1, 32); p.run (.4);
    CHECK (lv (60) < a0 * .35f && std::abs (lv (64) - b0) < b0 * .1f, "pressure is per note: %.3f->%.3f, %.3f->%.3f", a0, lv (60), b0, lv (64));

    // controllers that never send pressure must still sound
    Rig q; q.set (P::midiMode, 1); q.set (P::presAmt, 1); q.on (60, 100, 1); q.run (.2); CHECK (q.rms() > .02, "no-pressure controller %.4f", q.rms());

    // timbre (CC74) opens the filter of one note only
    Rig t; t.set (P::midiMode, 1); t.set (P::aWave, 2); t.set (P::fCut, 300); t.set (P::fKey, 0); t.set (P::timbAmt, 1); t.on (60, 100, 1); t.on (72, 100, 2); t.run (.3);
    const float x0 = t.voice (60)->level(), y0 = t.voice (72)->level();
    t.midi (0xB1, 74, 127); t.run (.4);
    CHECK (t.voice (60)->level() > x0 * 1.1f && std::abs (t.voice (72)->level() - y0) < y0 * .05f, "per-note timbre %.3f->%.3f", x0, t.voice (60)->level());

    // after note-off the channel is reused: the old tail must not follow the new note's bend
    Rig r; r.set (P::midiMode, 1); r.set (P::aR, 2); r.on (60, 100, 1); r.run (.1); r.off (60, 1); r.run (.01); r.bend (1, .5); r.on (70, 100, 1); r.run (.1);
    bool frozen = false; for (auto& v : r.e.getSynth().voices) if (v.active() && ! v.keyDown) frozen = std::abs (v.pitch() - 60) < .01;
    CHECK (frozen, "released note keeps its pitch");

    // MPE configuration message and RPN 0 bend range
    Rig c; c.set (P::midiMode, 1); c.run (.01);
    c.midi (0xB0, 101, 0); c.midi (0xB0, 100, 6); c.midi (0xB0, 6, 5); c.run (.01);
    c.on (60, 100, 5); c.on (62, 100, 9); c.run (.05); CHECK (c.voices() == 1, "zone of 5 members ignores channel 10");
    c.midi (0xB5, 101, 0); c.midi (0xB5, 100, 0); c.midi (0xB5, 6, 24); c.bend (5, .5); c.run (.1);
    CHECK (std::abs (c.pitch (5) - 72) < .02, "RPN bend range %.3f", c.pitch (5));
    for (int m = 1; m <= 15; m += 7) { Rig z; z.set (P::midiMode, 1); z.set (P::mpeMembers, float (m)); z.on (60, 100, m); z.run (.05); CHECK (z.voices() == 1, "member channel %d", m); }
}

static void testStandardMidi()
{
    Rig g; g.on (60); g.on (67, 100, 3); g.run (.05); // any channel plays
    CHECK (g.voices() == 2, "all channels play");
    g.bend (0, 1); g.run (.1);
    CHECK (std::abs (g.voice (60)->pitch() - 62) < .01 && std::abs (g.voice (67)->pitch() - 69) < .01, "global bend");
    g.bend (0, 0); g.midi (0xB0, 64, 127); g.off (60); g.off (67); g.run (.4); CHECK (g.voices() == 2, "sustain holds");
    g.midi (0xB0, 64, 0); g.run (.5); CHECK (g.voices() == 0, "sustain releases");
    g.on (60); g.midi (0xB0, 11, 127); g.run (.2); g.run (.1); const double full = g.rms(); g.midi (0xB0, 11, 40); g.run (.2); g.run (.1);
    CHECK (g.rms() < full * .45, "CC11 expression %.3f -> %.3f", full, g.rms());
    g.midi (0xB0, 11, 127);
    Rig v; v.set (P::velAmt, 1); v.on (60, 127); v.run (.2); const double loud = v.rms(); v.off (60); v.run (.5); v.on (60, 30); v.run (.2);
    CHECK (v.rms() < loud * .4, "velocity dynamics");
    Rig w; w.set (P::vDelay, 0); w.set (P::vAttack, 0); w.set (P::vRandom, 0); w.set (P::vType, 1); w.on (60); w.midi (0xB0, 1, 127); w.run (.2);
    double lo = 1e9, hi = 0; for (int i = 0; i < 400; ++i) { w.run (.002); lo = std::min (lo, w.pitch (0)); hi = std::max (hi, w.pitch (0)); }
    CHECK (std::abs ((hi - lo) * 50 - 45) < 4, "mod wheel vibrato depth %.1f ct", (hi - lo) * 50);
    // aftertouch, channel and polyphonic, in standard mode
    Rig a; a.set (P::aWave, 2); a.set (P::fCut, 300); a.set (P::timbAmt, 1); a.on (60); a.run (.2); a.run (.1); const double dark = a.maxStep(); a.midi (0xD0, 127); a.run (.2); a.run (.1);
    CHECK (a.maxStep() > dark * 1.5, "channel aftertouch opens timbre");

    // MIDI Learn: binds, moves the parameter at once, reports to the message thread, exact range mapping
    Rig l; l.e.learnParam = P::fCut; l.midi (0xB0, 21, 0); l.run (.01);
    CHECK (l.e.cc[21].param == P::fCut && l.e.learnParam == -1 && std::abs (l.e.param (P::fCut) - 20) < .01, "learn binds");
    l.midi (0xB0, 21, 127); l.run (.01); CHECK (std::abs (l.e.param (P::fCut) - 20000) < 1, "learned CC controls cutoff %.1f", l.e.param (P::fCut));
    Engine::CcMove mv; int moves = 0; while (l.e.popCcMove (mv)) ++moves; CHECK (moves == 2 && mv.param == P::fCut && mv.value == 1.0f, "moves reported");
    l.set (P::ccVib, 20); l.midi (0xB0, 20, 100); l.on (60); l.run (.1); CHECK (l.voices() == 1, "CC reassignment accepted");

    // switching modes releases notes and leaves no residue
    Rig s; s.on (60); s.bend (0, 1); s.run (.1); s.set (P::midiMode, 1); s.run (.5); CHECK (s.voices() == 0, "mode switch releases");
    s.on (60, 100, 1); s.run (.1); CHECK (std::abs (s.pitch (1) - 60) < .01, "no bend residue %.3f", s.pitch (1));
}

static void testRibbon()
{
    Rig g; g.set (P::rbRange, 12); g.set (P::rbGlide, .05f); g.on (60); g.run (.2);
    g.set (P::rbTouch, 1); g.set (P::rbPos, 1); g.block = 16;
    double prev = g.pitch (0), biggest = 0;
    for (int i = 0; i < 600; ++i) { g.run (16.0 / 48000 + 1e-9); biggest = std::max (biggest, std::abs (g.pitch (0) - prev)); prev = g.pitch (0); }
    CHECK (std::abs (prev - 72) < .01, "full ribbon = +12 st, got %.3f", prev - 60);
    CHECK (biggest < .35, "ribbon moves continuously, largest step %.3f st", biggest);
    g.block = 256; g.run (.2); CHECK (g.maxStep() < .06, "no click");
    g.set (P::rbTouch, 0); g.set (P::rbPos, 0); g.set (P::rbReturn, .02f); g.run (.5); CHECK (std::abs (g.pitch (0) - 60) < .01, "returns to centre");

    RibbonEngine::Input in {}; in.range = 24; in.quant = 1; in.position = 3.4f / 24; CHECK (RibbonEngine::target (in) == 3, "semitone quantise");
    in.quant = 2; in.scale = 0; in.root = 0; in.reference = 60;
    int wrong = 0; for (int i = -240; i <= 240; ++i) { in.position = float (i) / 240; const int pc = ((int (RibbonEngine::target (in)) % 12) + 12) % 12; wrong += ! ((0xAB5 >> pc) & 1); }
    CHECK (wrong == 0, "C major scale quantise, %d outside", wrong);

    Rig p; p.set (P::rbUse, 1); p.set (P::rbRange, 24); p.set (P::rbPos, -.5f); p.set (P::rbTouch, 1); p.run (.1);
    CHECK (p.voices() == 1 && std::abs (p.pitch (kRibbonCh) - 48) < .02, "Play mode sounds the touched pitch %.2f", p.pitch (kRibbonCh));
    p.set (P::rbTouch, 0); p.run (.5); CHECK (p.voices() == 0, "lifting the finger ends the note");
    p.set (P::rbTouch, 1); p.run (.1); p.set (P::rbHold, 1); p.run (.05); p.set (P::rbTouch, 0); p.run (.4); CHECK (p.voices() == 1, "hold sustains");
    p.set (P::rbHold, 0); p.run (.5); CHECK (p.voices() == 0, "hold off releases");

    Rig b; b.set (P::rbFromPB, 1); b.set (P::rbRange, 7); b.on (60); b.bend (0, 1); b.run (.5); CHECK (std::abs (b.pitch (0) - 67) < .02, "pitch bend drives ribbon %.2f", b.pitch (0));
    b.set (P::rbFromMW, 1); b.midi (0xB0, 1, 127); b.run (.6); double lo = 1e9, hi = 0; for (int i = 0; i < 300; ++i) { b.run (.002); lo = std::min (lo, b.pitch (0)); hi = std::max (hi, b.pitch (0)); }
    CHECK (hi - lo > .5, "mod wheel drives ribbon vibrato %.2f", hi - lo);
}

static void testGlideAndVibrato()
{
    for (int mode = 0; mode < 2; ++mode)
    {
        Rig g; g.set (P::voiceMode, 1); g.set (P::gOn, 1); g.set (P::gTime, .2f); g.set (P::gMode, float (mode));
        g.on (48); g.run (.1); g.on (72); g.run (.1);
        const double mid = g.pitch (0); // constant time: half way. constant rate: 0.2 s per octave = a quarter of the way
        CHECK (std::abs (mid - (mode == 0 ? 60 : 54)) < .3, "glide mode %d at 0.1 s: %.2f", mode, mid);
        g.run (.45); CHECK (std::abs (g.pitch (0) - 72) < .01, "glide arrives");
    }
    Rig l; l.set (P::voiceMode, 1); l.set (P::gOn, 1); l.set (P::gTime, 1); l.on (48); l.run (.05); l.off (48); l.run (.3); l.on (60); l.run (.05);
    CHECK (std::abs (l.pitch (0) - 60) < .01, "legato glide only when overlapping");
    Rig p; p.set (P::gOn, 1); p.set (P::gPoly, 1); p.set (P::gLegato, 0); p.set (P::gTime, .4f); p.on (60); p.run (.02); p.on (72); p.run (.2);
    CHECK (std::abs (p.voice (72)->pitch() - 66) < .5 && std::abs (p.voice (60)->pitch() - 60) < .01, "poly glide per voice %.2f", p.voice (72)->pitch());
    Rig m; m.set (P::midiMode, 1); m.set (P::voiceMode, 1); m.set (P::gOn, 1); m.set (P::gTime, .1f); m.on (60, 100, 1); m.run (.1); m.bend (2, 0); m.on (64, 100, 2); m.run (.3); m.bend (2, 1.0 / 48); m.run (.1);
    CHECK (std::abs (m.pitch (2) - 65) < .02, "mono glide follows the newest MPE channel %.2f", m.pitch (2));

    for (int type = 0; type < 3; ++type)
    {
        Rig v; v.set (P::vType, float (type)); v.set (P::vDepth, 50); v.set (P::vRate, 6); v.set (P::vDelay, .3f); v.set (P::vAttack, .2f); v.set (P::vRandom, type == 1 ? 0.f : .3f);
        v.on (60); v.midi (0xD0, 100); v.block = 48; double early = 0, late = 0, step = 0, prev = 60; int cross = 0; double pc = 0;
        for (int i = 0; i < 2600; ++i)
        {
            v.run (.001); const double d = v.pitch (0) - 60; if (i > 20) step = std::max (step, std::abs (v.pitch (0) - prev)); prev = v.pitch (0);
            if (i < 290) early = std::max (early, std::abs (d)); if (i > 600) { late = std::max (late, std::abs (d)); cross += pc < 0 && d >= 0; } pc = d;
        }
        CHECK (early < .02, "vibrato delay, model %d %.3f", type, early);
        CHECK (late > .3 && late < .95, "vibrato depth, model %d %.3f", type, late);
        CHECK (step < .06, "vibrato is smooth, model %d %.3f", type, step);
        CHECK (type == 2 || std::abs (cross / 2.0 - 6) <= 1.0, "vibrato rate, model %d %.1f Hz", type, cross / 2.0);
    }
    Rig a, b; for (auto* r : { &a, &b }) { r->set (P::vDepth, 60); r->set (P::vDelay, 0); r->set (P::vAttack, 0); r->set (P::vRandom, 0); r->set (P::vType, 1); }
    b.set (P::vGlobal, 1);
    double da = 0, db = 0; for (auto* r : { &a, &b }) { r->on (60); r->run (.07); r->on (72); r->run (.03); for (int i = 0; i < 200; ++i) { r->run (.003); double& d = r == &a ? da : db; d = std::max (d, std::abs (r->voice (72)->pitch() - r->voice (60)->pitch() - 12)); } }
    CHECK (da > .3 && db < .001, "per-voice vs global vibrato %.3f %.3f", da, db);
}

static std::vector<int> onsets (const std::vector<float>& x, int hold)
{
    std::vector<int> o; int quiet = 1 << 20;
    for (std::size_t i = 0; i < x.size(); ++i) { if (std::abs (x[i]) > 2e-4f) { if (quiet > hold) o.push_back (int (i)); quiet = 0; } else ++quiet; }
    return o;
}

static void testSequencers()
{
    // 120 bpm, 1/16 = 6000 samples at 48 kHz: onsets must land on the grid to within a couple of samples
    for (int block : { 64, 333, 512 })
    {
        Rig g; g.block = block; g.set (P::aA, .001f); g.set (P::aR, .005f); g.set (P::arOn, 1); g.set (P::arRate, 4); g.set (P::arGate, .3f); g.set (P::arMode, 0); g.run (.01);
        g.t = { true, true, 0, 120 }; g.on (60); g.on (64); g.on (67); g.run (2);
        const auto o = onsets (g.L, 1500); CHECK (o.size() == 16, "arp notes %zu", o.size());
        int err = 0; for (std::size_t i = 0; i < o.size(); ++i) err = std::max (err, std::abs (o[i] - int (i) * 6000)); CHECK (err < 12, "arp timing error %d samples at block %d", err, block);
        g.off (60); g.off (64); g.off (67); g.run (.5); CHECK (g.voices() == 0, "arp stops");
    }
    Rig s; s.set (P::aA, .001f); s.set (P::aR, .005f); s.set (P::sqOn, 1); s.set (P::sqLen, 4); s.set (P::sqRate, 4); s.set (P::sqSwing, .5f); s.set (P::s1Note + 5 * 2, 12); s.set (P::s4On, 0); s.set (P::sqPlay, 1); s.set (P::sqRoot, 84); for (int i = 0; i < 4; ++i) s.set (P::s1Gate + 5 * i, .15f);
    s.run (.01); s.t = { true, true, 0, 120 }; s.run (2); auto o = onsets (s.L, 1000);
    CHECK (o.size() == 12, "sequencer: 3 of 4 steps on, %zu", o.size());
    if (o.size() > 3) CHECK (std::abs (o[1] - 7500) < 12 && std::abs (o[2] - 12000) < 12 && std::abs (o[3] - 24000) < 12, "swing + grid %d %d %d", o[1], o[2], o[3]);
    s.t.playing = false; s.run (.3); CHECK (s.voices() == 0, "transport stop silences the sequencer");

    const auto bounce = [] { Rig r; r.set (P::sqOn, 1); r.set (P::sqPlay, 1); r.set (P::sqRand, 1); r.set (P::sqDir, 3); for (int i = 0; i < 16; ++i) r.set (P::s1Note + 5 * i, float (i)); r.run (.01); r.t = { true, true, 8, 97 }; std::vector<int> v; for (int i = 0; i < 300; ++i) { r.run (.01); for (auto& x : r.e.getSynth().voices) if (x.active() && x.keyDown) v.push_back (x.note); } return v; };
    CHECK (bounce() == bounce(), "randomised pattern is deterministic");
    Rig k; k.set (P::sqOn, 1); k.set (P::sqClock, 1); k.set (P::tempo, 120); k.on (50); k.run (1); CHECK (k.voices() > 0 || k.rms() > .001, "internal clock, key triggered"); k.off (50); k.run (.5); CHECK (k.voices() == 0, "key up stops");
    Rig h; h.set (P::arOn, 1); h.set (P::arHold, 1); h.set (P::arGate, .9f); h.on (60); h.run (.2); h.off (60); h.run (1); CHECK (h.rms() > .005, "arp hold"); h.set (P::arHold, 0); h.run (1); CHECK (h.voices() == 0, "arp hold off");
    for (int mode = 0; mode < 5; ++mode) { Rig r; r.set (P::arOn, 1); r.set (P::arMode, float (mode)); r.set (P::arOct, 3); r.set (P::arRate, 5); r.on (60); r.on (64); int lo = 127, hi = 0; for (int i = 0; i < 300; ++i) { r.run (.01); for (auto& v : r.e.getSynth().voices) if (v.active()) { lo = std::min (lo, v.note); hi = std::max (hi, v.note); } } CHECK (lo == 60 && hi == 88, "arp mode %d range %d..%d", mode, lo, hi); }
}

static void testModulation()
{
    const auto spread = [] (int dst, int src, float amt)
    {
        Rig a, b; for (auto* r : { &a, &b }) { r->set (P::opMode, 3); r->set (P::aWave, 2); r->set (P::fCut, 2800); r->set (P::vRandom, 0); r->set (P::vDepth, 20); r->set (P::vDelay, 0); r->set (P::vAttack, 0); r->set (P::cExcite, 1); r->set (P::l1Rate, 3); r->set (P::xmOn, 1); }
        b.set (P::m8Src, float (src)); b.set (P::m8Dst, float (dst)); b.set (P::m8Amt, amt);
        for (auto* r : { &a, &b }) { r->midi (0xB0, 1, 90); r->midi (0xD0, 90); r->on (67); r->run (.6); }
        double d = 0, e = 0; for (std::size_t i = 0; i < a.L.size(); ++i) { d += std::pow (a.L[i] - b.L[i], 2) + std::pow (a.R[i] - b.R[i], 2); e += std::pow (a.L[i], 2) + std::pow (a.R[i], 2); }
        return std::sqrt (d / e);
    };
    for (int dst = 1; dst < int (Dst::count); ++dst) { const double d = spread (dst, int (Src::lfo1), .6f); CHECK (d > .005, "destination %d has no effect (%.4f)", dst, d); }
    for (int src = 1; src < int (Src::count); ++src)
    {
        if (src == int (Src::mpePressure) || src == int (Src::mpeTimbre) || src == int (Src::ribbon) || src == int (Src::seq)) continue;
        const double d = spread (int (Dst::cutoff), src, .7f); CHECK (d > .01, "source %d has no effect (%.4f)", src, d);
    }
}

static void testEveryParameterMatters()
{
    // "No decorative controls": with a rich patch, moving any sound parameter must change the audio.
    const auto render = [] (int id, float value)
    {
        Rig r; for (int i = 0; i < P::count; ++i) r.set (i, paramInfo (i).def);
        for (int i : { P::xmOn, P::xsOn, P::xiOn, P::xfOn, P::satOn, P::choOn, P::dlyOn, P::widOn, P::gOn, P::gPoly }) r.set (i, 1);
        r.set (P::opMode, 3); r.set (P::aWave, 5); r.set (P::aDetune, 9); r.set (P::fCut, 2500); r.set (P::vDepth, 20); r.set (P::vDelay, .02f); r.set (P::vAttack, .05f); r.set (P::gLegato, 0); r.set (P::rbPos, .4f);
        r.set (P::m1Src, 1); r.set (P::m1Dst, 10); r.set (P::m1Amt, .3f); r.set (P::m2Src, 2); r.set (P::m2Dst, 9); r.set (P::m2Amt, .5f);
        r.set (P::dlyTime, .1f); r.set (P::dlyFb, .5f); r.set (P::l1Rate, 4); r.set (P::l2Rate, 5); r.set (P::rbVibDepth, 30); r.set (P::aS, .5f); r.set (P::aD, .1f); r.set (P::cExcite, .5f); r.set (P::xiJump, .4f); r.set (P::bFmAmt, .3f); r.set (P::revSize, .3f);
        const auto grp = [id] (int a, int b) { return id >= a && id <= b; };
        if (id == P::aPW) r.set (P::aWave, 4);
        if (grp (P::busNote, P::busMix)) r.set (P::resRoute, 2);
        if (id == P::uniVoices || id == P::uniDetune || id == P::uniSpread) r.set (P::voiceMode, 2);
        if (id == P::legato) r.set (P::voiceMode, 1);
        if (id == P::gLegato) { r.set (P::gLegato, 1); }
        if (grp (P::arOn, P::arSync)) r.set (P::arOn, 1);
        if (grp (P::sqOn, P::s16Mod)) { r.set (P::sqOn, 1); r.set (P::sqRate, 5); r.set (P::m3Src, int (Src::seq)); r.set (P::m3Dst, 10); r.set (P::m3Amt, .6f); for (int s = 0; s < 16; ++s) { r.set (P::s1Note + 5 * s, float (s % 5)); r.set (P::s1Vel + 5 * s, .5f); r.set (P::s1Mod + 5 * s, float (s % 3) * .3f); } }
        if (id == P::sqRoot) r.set (P::sqPlay, 1);
        if (id == P::tempo) r.set (P::arOn, 1);
        if (id == P::rbScale || id == P::rbRoot) { r.set (P::rbQuant, 2); r.set (P::rbPos, .52f); }
        if (id == P::rbBase) r.set (P::rbUse, 1);
        if (id == P::dlyDiv) r.set (P::dlySync, 1);
        if (id == P::atTarget || id == P::presAmt) r.set (P::atTarget, 1);
        if (grp (P::mpeMembers, P::mpeMaster) || id == P::midiMode) r.set (P::midiMode, id == P::midiMode ? 0.f : 1.f);
        for (int m = 3; m <= 8; ++m) if (grp (P::m1Src + 4 * (m - 1), P::m1Pol + 4 * (m - 1))) { r.set (P::m1Src + 4 * (m - 1), 1); r.set (P::m1Dst + 4 * (m - 1), 10); r.set (P::m1Amt + 4 * (m - 1), .4f); }
        if (id == P::ccVib || id == P::ccExpr || id == P::ccTimb || id == P::ccSus) {}
        if (id == P::rbHold) r.set (P::rbReturn, 1);
        r.set (id, value);
        if (id == P::arOct) r.set (P::arRate, 5);
        if (id == P::rbGlide) r.set (P::rbHold, 1);
        if (id == P::widOn) r.set (P::widAmt, 1.6f);
        if (id == P::tempo) r.set (P::arSync, 0);
        if (id == P::ccSus) r.set (P::cOn, 0);
        r.e.prepare (48000, 512); r.t = { true, true, 0, 131 };
        const bool pattern = grp (P::arOn, P::s16Mod);
        const int ch = r.e.param (P::midiMode) > .5f ? 1 : 0;
        const bool play = r.e.param (P::rbUse) > .5f; if (play) r.set (P::rbTouch, 1);
        for (int c : { 1, 11, 74 }) if (! (ch == 1 && c == 74)) r.midi (0xB0, c, c == 11 ? 90 : 60);
        r.midi (0xD0 | ch, 70); r.bend (ch, .3); r.bend (0, .4);
        r.on (57, 90, ch); r.run (.12); std::vector<float> out = r.L; const auto cat = [&] { out.insert (out.end(), r.L.begin(), r.L.end()); out.insert (out.end(), r.R.begin(), r.R.end()); };
        r.midi (0xB0, 64, 127); r.on (64, 60, ch == 1 ? 2 : 0); r.run (.25); cat();
        for (int i = 0; i < 8; ++i) r.on (66 + i * 2, 70, ch == 1 ? 3 + i : 0);
        r.midi (0xD0 | ch, 20); r.set (P::rbPos, -.3f); r.run (pattern ? 1.1 : .1); cat(); r.off (57, ch); r.off (64, ch == 1 ? 2 : 0); for (int i = 0; i < 8; ++i) r.off (66 + i * 2, ch == 1 ? 3 + i : 0);
        r.run (.1); cat(); r.set (P::rbTouch, 0); r.set (P::rbPos, 0); r.midi (0xB0, 64, 0); r.run (1.2); cat();
        r.on (45, 90, ch); r.run (.2); cat();
        return out;
    };
    int dead = 0;
    for (int id = 0; id < P::count; ++id)
    {
        if (id == P::rbTouch) continue; // momentary gesture, covered by the ribbon test
        const auto& p = paramInfo (id);
        const float d = p.def, other = p.kind == ParamKind::Float ? (d < (p.min + p.max) / 2 ? lerp (p.min, p.max, .8f) : lerp (p.min, p.max, .15f)) : (d >= p.max ? p.min : (p.kind == ParamKind::Int ? std::min (p.max, d + 5) : d + 1));
        const auto a = render (id, d), b = render (id, other);
        double e = 0; for (std::size_t i = 0; i < std::min (a.size(), b.size()); ++i) e = std::max (e, double (std::abs (a[i] - b[i])));
        if (! (e > 1e-4)) { ++dead; std::printf ("    no audible effect: %s (%.6f)\n", p.id, e); }
    }
    CHECK (dead == 0, "%d dead parameters", dead);
}

static void testStability()
{
    // feedback safety: worst-case settings, long run, every model and rate
    for (double sr : { 44100.0, 192000.0 })
        for (int model = 0; model < 3; ++model)
        {
            Rig g (sr); g.block = 512; g.set (P::opMode, 3); g.set (P::cModel, float (model)); g.set (P::xfOn, 1); g.set (P::xfAmt, 1); g.set (P::xfDrive, 1); g.set (P::xfTone, 1); g.set (P::cReso, 1); g.set (P::cDecay, 20); g.set (P::cDamp, 0); g.set (P::cLevel, 1); g.set (P::masterVol, 6);
            g.set (P::dlyOn, 1); g.set (P::dlyFb, .95f); g.set (P::dlyMix, 1); g.set (P::revOn, 1); g.set (P::revMode, 2); g.set (P::revDecay, 20); g.set (P::revMix, 1);
            for (int i = 0; i < 8; ++i) g.on (40 + i * 5, 127);
            double pk = 0; bool finite = true; for (int i = 0; i < 12; ++i) { g.run (1); pk = std::max (pk, g.peak()); for (float x : g.L) finite = finite && std::isfinite (x); }
            CHECK (finite && pk <= 1.0 && pk > .1, "feedback model %d peak %.2f", model, pk);
            for (int i = 0; i < 8; ++i) g.off (40 + i * 5); g.set (P::revOn, 0); g.set (P::dlyOn, 0); g.run (1); g.run (25); g.run (1); CHECK (g.rms() < .02, "feedback dies after release: %.4f", g.rms());
        }
    { // freeze is lossless but never grows
        Rig g; g.set (P::revOn, 1); g.set (P::revMix, 1); g.on (60); g.run (1); g.set (P::revFreeze, 1); g.run (.5); g.off (60); g.run (2); g.run (2); const double a = g.rms(); g.run (20); g.run (2); const double b = g.rms();
        CHECK (a > .003 && std::abs (20 * std::log10 (b / a)) < .5, "freeze %.4f -> %.4f", a, b);
    }
    Rng rng (7); // random patches, random automation, random MIDI, every sample rate and odd block sizes
    for (double sr : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
    {
        Rig g (sr); bool ok = true; double pk = 0;
        for (int round = 0; round < 60; ++round)
        {
            for (int k = 0; k < 25; ++k) { const int id = int (rng.next() % P::count); const auto& p = paramInfo (id); float v = lerp (p.min, p.max, rng.uni()); if (p.kind != ParamKind::Float) v = std::round (v); g.set (id, v); }
            for (int k = 0; k < 6; ++k) g.midi (int (0x80 | ((rng.next() % 7) << 4) | (rng.next() % 16)), int (rng.next() % 128), int (rng.next() % 128));
            g.block = 1 + int (rng.next() % 700); g.t = { (rng.next() & 1) != 0, (rng.next() & 1) != 0, rng.uni() * 100 - 4.0, 40 + rng.uni() * 200 };
            g.run (.06);
            for (float x : g.L) ok = ok && std::isfinite (x); pk = std::max (pk, g.peak());
        }
        CHECK (ok && pk <= 1.0, "fuzz at %.0f: peak %.2f", sr, pk);
        g.e.prepare (sr == 48000 ? 96000 : 48000, 512); g.sr = sr == 48000 ? 96000 : 48000; g.plain(); g.t = {}; g.run (.05); g.on (69); g.run (.1); g.run (.5);
        CHECK (std::abs (cents (g.hz(), 440)) < 1, "tuning after sample-rate change %.2f", g.hz());
    }
    // automation is click-free: sweep level and cutoff in big jumps
    Rig a; a.on (60); a.run (.2); const double calm = a.maxStep(); double worst = 0; for (int i = 0; i < 40; ++i) { a.set (P::aLevel, i & 1 ? 1.f : .1f); a.set (P::masterVol, i & 1 ? 0.f : -30.f); a.set (P::aWave, float (i % 6)); a.run (.03); worst = std::max (worst, a.maxStep()); }
    CHECK (worst < calm * 2 + .12, "automation steps %.3f (static %.3f)", worst, calm);
    // mono bus
    Engine e; e.prepare (48000, 256); std::vector<float> m (4800); const MidiEvent n { 0, 0x90, 60, 100 }; e.process (m.data(), nullptr, 4800, &n, 1, {}); double s = 0; for (float x : m) s += x * x; CHECK (s > .1, "mono output");
}

static void testRealtime()
{
    static Rig g; g.L.assign (512, 0); g.R = g.L; float v[P::count];
    MidiEvent ev[24]; int count = 0; std::vector<std::array<float, P::count>> sets (kNumFactoryPresets);
    for (int i = 0; i < kNumFactoryPresets; ++i) { loadFactoryPreset (i, v); std::copy (v, v + P::count, sets[std::size_t (i)].begin()); }
    gAllocs = 0; gTrack = true;
    for (int i = 0; i < 1200; ++i)
    {
        count = 0; for (int k = 0; k < 3; ++k) ev[count++] = { k * 100, std::uint8_t ((i + k) & 1 ? 0x90 : 0x80), std::uint8_t (40 + (i * 7 + k * 5) % 48), 100 };
        if (i % 6 == 0) for (int k = 0; k < P::count; ++k) g.e.setParam (k, sets[std::size_t ((i / 6) % kNumFactoryPresets)][std::size_t (k)]);
        g.e.process (g.L.data(), g.R.data(), 512, ev, count, { true, true, i * .02, 120 });
    }
    gTrack = false;
    CHECK (gAllocs == 0, "%d heap operations in the audio callback", gAllocs.load());
    CHECK (std::atomic<int>::is_always_lock_free && std::atomic<float>::is_always_lock_free, "atomics are lock-free");
}

static void testPresets()
{
    std::vector<std::vector<double>> feats; std::vector<std::string> names; int perCat[kNumCategories] {};
    static Engine e;
    for (int i = 0; i < kNumFactoryPresets; ++i)
    {
        float v[P::count]; CHECK (loadFactoryPreset (i, v), "recipe %d", i);
        ++perCat[factoryPreset (i).category];
        for (auto& n : names) CHECK (n != factoryPreset (i).name, "duplicate name %s", n.c_str());
        names.push_back (factoryPreset (i).name);
        for (int k = 0; k < P::count; ++k) e.setParam (k, v[k]);
        e.prepare (32000, 512);
        std::vector<float> l (32000 * 3), r (l.size()); const MidiEvent on { 0, 0x90, 57, 100 }, off { 0, 0x80, 57, 0 };
        for (int p = 0; p < int (l.size()); p += 500) e.process (l.data() + p, r.data() + p, 500, p == 0 ? &on : &off, p == 0 || p == 64000 ? 1 : 0, {});
        double pk = 0; for (std::size_t k = 0; k < l.size(); ++k) { pk = std::max (pk, double (std::max (std::abs (l[k]), std::abs (r[k])))); }
        CHECK (pk > .02 && pk < .99, "%s peak %.3f", factoryPreset (i).name, pk);
        std::vector<double> f; // fingerprint: envelope over time x coarse spectrum
        for (int w = 0; w < 6; ++w)
        {
            std::vector<std::complex<double>> a (4096); for (int k = 0; k < 4096; ++k) a[std::size_t (k)] = l[std::size_t (w * 15500 + 600 + k)] * (.5 - .5 * std::cos (kTwoPi * k / 4096)); fft (a);
            for (int b = 0; b < 16; ++b) { double s = 1e-7; for (int k = int (4 * std::exp2 (b * .55)); k < int (4 * std::exp2 ((b + 1) * .55)) && k < 2048; ++k) s += std::norm (a[std::size_t (k)]); f.push_back (10 * std::log10 (s + 1e-3)); }
        }
        feats.push_back (f);
    }
    for (int c : perCat) CHECK (c == 25, "category size %d", c);
    double closest = 1e9; int ca = 0, cb = 0;
    for (std::size_t a = 0; a < feats.size(); ++a) for (std::size_t b = a + 1; b < feats.size(); ++b) { double d = 0; for (std::size_t k = 0; k < feats[a].size(); ++k) d += std::pow (feats[a][k] - feats[b][k], 2); d = std::sqrt (d / double (feats[a].size())); if (d < closest) { closest = d; ca = int (a); cb = int (b); } }
    std::printf ("    closest pair: %s / %s, %.2f dB apart per band\n", names[std::size_t (ca)].c_str(), names[std::size_t (cb)].c_str(), closest);
    CHECK (closest > 1.5, "two presets sound alike");
}

static void benchmark()
{
    std::printf ("\nCPU, eight voices, share of one core:\n");
    for (double sr : { 48000.0, 96000.0, 192000.0 })
    {
        for (int heavy = 0; heavy < 2; ++heavy)
        {
            Rig g (sr); if (heavy) { for (int i = 0; i < P::count; ++i) g.set (i, paramInfo (i).def); for (int i : { P::xmOn, P::xsOn, P::xiOn, P::xfOn, P::satOn, P::choOn, P::dlyOn, P::widOn }) g.set (i, 1); g.set (P::opMode, 3); g.set (P::aWave, 2); g.set (P::aDetune, 9); g.set (P::resRoute, 2); g.set (P::bFmAmt, .4f); }
            for (int i = 0; i < 8; ++i) g.on (40 + 4 * i); g.run (.2);
            const auto t0 = std::chrono::steady_clock::now(); g.run (4); const double s = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
            std::printf ("    %6.0f Hz  %-26s %5.1f %%\n", sr, heavy ? "everything switched on" : "engine A only", 100 * s / 4);
        }
    }
}

int main (int argc, char** argv)
{
    const std::pair<const char*, std::function<void()>> tests[] = {
        { "Oscillator stability, tuning, anti-aliasing", testOscillators }, { "Voice allocation, 8-voice polyphony, mono, unison", testAllocation },
        { "MPE: per-note pitch, pressure, timbre, zones", testMpe }, { "Standard MIDI and MIDI Learn", testStandardMidi }, { "Ribbon", testRibbon },
        { "Glide and vibrato", testGlideAndVibrato }, { "Arpeggiator and sequencer timing", testSequencers }, { "Modulation matrix", testModulation },
        { "Every parameter changes the sound", testEveryParameterMatters }, { "DSP stability, feedback safety, sample rates, automation", testStability },
        { "Real-time safety", testRealtime }, { "Factory presets", testPresets } };
    for (auto& [name, fn] : tests)
    {
        if (argc > 1 && std::strcmp (argv[1], "--bench") != 0 && std::strstr (name, argv[1]) == nullptr) continue;
        const int before = failures; fn(); std::printf ("[%s] %s\n", failures == before ? " OK " : "FAIL", name); std::fflush (stdout);
    }
    if (argc > 1 && std::strcmp (argv[1], "--bench") == 0) benchmark();
    std::printf ("\n%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
