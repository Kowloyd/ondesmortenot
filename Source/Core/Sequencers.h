#pragma once
#include "Dsp.h"

namespace ondes
{
/** Musical step grid. Works from the host position (sample-locked, deterministic) or free-running. */
class StepClock
{
public:
    void restart() noexcept { pos = 0; next = 0; }

    /** Call before each chunk. stepsPerSample is the current speed; hostPos >= -1e9 locks to the host. */
    void prepare (double stepsPerSample, float swingAmount, bool lockToHost, double hostPos) noexcept
    {
        inc = stepsPerSample; swing = 0.5 * swingAmount;
        if (lockToHost)
        {
            if (! locked || std::abs (hostPos - pos) > 0.02) next = nextFrom (hostPos); // start, seek or loop
            pos = hostPos;
        }
        locked = lockToHost;
    }
    bool due() const noexcept { return pos >= startOf (next) - inc * 0.5; }
    std::int64_t fire() noexcept { return next++; }
    int samplesUntil (double target) const noexcept { return std::max (1, int (std::ceil ((target - pos) / inc - 0.5))); }
    int samplesUntilNext() const noexcept { return samplesUntil (startOf (next)); }
    void advance (int n) noexcept { pos += inc * n; }
    double startOf (std::int64_t k) const noexcept { return double (k) + ((k & 1) ? swing : 0.0); }
    double position() const noexcept { return pos; }
    double halfSample() const noexcept { return inc * 0.5; }
private:
    std::int64_t nextFrom (double p) const noexcept { auto k = std::int64_t (std::floor (p)) - 1; while (startOf (k) < p - inc * 0.5) ++k; return k; }
    double pos = 0, inc = 1.0e-4, swing = 0;
    std::int64_t next = 0;
    bool locked = false;
};

struct HeldKey { int ch = 0, note = 0; float vel = 0; bool down = true; };

/** Fixed-capacity, order-preserving list of keys. */
class KeyList
{
public:
    void clear() noexcept { count = 0; }
    int size() const noexcept { return count; }
    const HeldKey& operator[] (int i) const noexcept { return keys[std::size_t (i)]; }
    void add (const HeldKey& k) noexcept { remove (k.ch, k.note); if (count < int (keys.size())) keys[std::size_t (count++)] = k; }
    void remove (int ch, int note) noexcept
    {
        for (int i = 0; i < count; ++i)
            if (keys[std::size_t (i)].note == note && keys[std::size_t (i)].ch == ch) { std::copy (keys.begin() + i + 1, keys.begin() + count, keys.begin() + i); --count; return; }
    }
    void lift (int ch, int note) noexcept { for (int i = 0; i < count; ++i) if (keys[std::size_t (i)].note == note && keys[std::size_t (i)].ch == ch) keys[std::size_t (i)].down = false; }
    void dropLifted() noexcept { int w = 0; for (int i = 0; i < count; ++i) if (keys[std::size_t (i)].down) keys[std::size_t (w++)] = keys[std::size_t (i)]; count = w; }
    bool anyDown() const noexcept { for (int i = 0; i < count; ++i) if (keys[std::size_t (i)].down) return true; return false; }
private:
    std::array<HeldKey, 32> keys {}; int count = 0;
};

/** Shared by both sequencers: one sounding note with a scheduled end. */
struct GatedNote { bool on = false; int ch = 0, note = 0; double end = 0; };

class Arpeggiator
{
public:
    enum Mode { up, down, upDown, random, asPlayed };
    struct Settings { int mode, octaves; float gate; bool retrigger, hold; };

    template <typename Off> void reset (Off&& off) noexcept { if (cur.on) off (cur.ch, cur.note); cur.on = false; keys.clear(); index = 0; }

    void noteOn (int ch, int note, float vel, const Settings& s, bool hostLocked) noexcept
    {
        const bool first = ! keys.anyDown();
        if (first && s.hold) keys.clear();       // a new chord replaces the held one
        if (first && keys.size() == 0) { if (! hostLocked) clock.restart(); index = 0; }
        else if (first && s.retrigger) index = 0;
        if (s.retrigger && keys.anyDown()) index = 0;
        keys.add ({ ch, note, vel, true });
    }
    void noteOff (int ch, int note, bool hold) noexcept { if (hold) keys.lift (ch, note); else keys.remove (ch, note); }
    void holdChanged (bool hold) noexcept { if (! hold) keys.dropLifted(); }

    template <typename On, typename Off> void tick (const Settings& s, On&& on, Off&& off) noexcept
    {
        if (cur.on && clock.position() >= cur.end - clock.halfSample() && ! (tied (s) && clock.due() && keys.size() > 0)) { off (cur.ch, cur.note); cur.on = false; }
        if (! clock.due()) return;
        const auto k = clock.fire();
        if (keys.size() == 0) { if (cur.on) { off (cur.ch, cur.note); cur.on = false; } return; }
        const auto old = cur;
        const HeldKey n = pick (s);
        if (old.on && old.ch == n.ch && old.note == n.note) off (old.ch, old.note);
        on (n.ch, n.note, n.vel);
        if (old.on && ! (old.ch == n.ch && old.note == n.note)) off (old.ch, old.note); // after the new note: mono modes stay legato
        cur = { true, n.ch, n.note, clock.startOf (k) + double (s.gate) * (clock.startOf (k + 1) - clock.startOf (k)) };
    }
    int samplesUntilEvent() const noexcept { const int a = clock.samplesUntilNext(); return cur.on && cur.end > clock.position() ? std::min (a, clock.samplesUntil (cur.end)) : a; }
    bool idle() const noexcept { return keys.size() == 0 && ! cur.on; }
    StepClock clock;

private:
    static bool tied (const Settings& s) noexcept { return s.gate > 0.995f; }
    HeldKey pick (const Settings& s) noexcept
    {
        const int n = keys.size(), total = n * s.octaves;
        std::array<HeldKey, 32> order {};
        for (int i = 0; i < n; ++i) order[std::size_t (i)] = keys[i];
        if (s.mode != asPlayed) std::sort (order.begin(), order.begin() + n, [] (auto& a, auto& b) { return a.note < b.note; });
        int i = 0;
        switch (s.mode)
        {
            case down:   i = total - 1 - index % total; break;
            case upDown: { const int len = std::max (1, 2 * total - 2); const int j = index % len; i = j < total ? j : len - j; break; }
            case random: i = int (rng.next() % std::uint32_t (total)); break;
            default:     i = index % total; break;
        }
        ++index;
        HeldKey k = order[std::size_t (i % n)];
        k.note = std::min (127, k.note + 12 * (i / n));
        return k;
    }
    KeyList keys; GatedNote cur; int index = 0; Rng rng { 0xA11CE };
};

class StepSequencer
{
public:
    enum Direction { forward, reverse, pingPong, random };
    struct Step { bool on; int note; float gate, vel, mod; };
    struct Settings { int length, direction, root; float randomize; bool freeRun; };

    template <typename Off> void reset (Off&& off) noexcept { if (cur.on) off (cur.ch, cur.note); cur.on = false; keys.clear(); step = -1; }
    void noteOn (int ch, int note, float vel, bool hostLocked) noexcept { if (keys.size() == 0 && ! hostLocked) clock.restart(); keys.add ({ ch, note, vel, true }); }
    void noteOff (int ch, int note) noexcept { keys.remove (ch, note); }

    /** getStep(i) supplies step data, setMod(v) receives the step's modulation amount. */
    template <typename Get, typename On, typename Off, typename Mod>
    void tick (const Settings& s, Get&& getStep, On&& on, Off&& off, Mod&& setMod) noexcept
    {
        const bool running = s.freeRun || keys.size() > 0;
        const bool dueNow = clock.due();
        if (cur.on && (! running || (clock.position() >= cur.end - clock.halfSample() && ! (dueNow && tiedStep)))) { off (cur.ch, cur.note); cur.on = false; }
        if (! dueNow) return;
        const auto k = clock.fire();
        if (! running) { step = -1; return; }
        step = indexFor (k, s);
        Step st = getStep (step);
        const auto h = std::uint32_t (k) * 2654435761u; // position-based: every pass and bounce is identical
        if (s.randomize > 0)
        {
            if (hash01 (h) < 0.6f * s.randomize) st.note = getStep (int (hash01 (h + 1) * 0.999f * s.length)).note;
            st.vel = clamp01 (st.vel * (1 + 0.7f * s.randomize * (hash01 (h + 2) * 2 - 1)));
            st.gate = std::clamp (st.gate * (1 + 0.6f * s.randomize * (hash01 (h + 3) * 2 - 1)), 0.05f, 1.0f);
            if (hash01 (h + 4) < 0.2f * s.randomize) st.on = false;
        }
        setMod (st.mod);
        const auto old = cur;
        if (! st.on) { if (old.on) { off (old.ch, old.note); cur.on = false; } return; }
        const HeldKey root = s.freeRun ? HeldKey { 16, s.root, 1.0f, true } : keys[keys.size() - 1];
        const int note = std::clamp (root.note + st.note, 0, 127);
        if (old.on && old.note == note && old.ch == root.ch) off (old.ch, old.note);
        on (root.ch, note, clamp01 (std::max (0.02f, st.vel * (s.freeRun ? 1.0f : 0.35f + 0.65f * root.vel))));
        if (old.on && ! (old.note == note && old.ch == root.ch)) off (old.ch, old.note);
        tiedStep = st.gate > 0.995f;
        cur = { true, root.ch, note, clock.startOf (k) + double (st.gate) * (clock.startOf (k + 1) - clock.startOf (k)) };
    }
    int samplesUntilEvent() const noexcept { const int a = clock.samplesUntilNext(); return cur.on && cur.end > clock.position() ? std::min (a, clock.samplesUntil (cur.end)) : a; }
    int currentStep() const noexcept { return step; }
    bool sounding() const noexcept { return cur.on; }
    StepClock clock;

private:
    static int indexFor (std::int64_t k, const Settings& s) noexcept
    {
        const auto mod = [] (std::int64_t a, std::int64_t b) { return int (((a % b) + b) % b); };
        const int len = std::max (1, s.length);
        switch (s.direction)
        {
            case reverse:  return len - 1 - mod (k, len);
            case pingPong: { const int cyc = std::max (1, 2 * len - 2), j = mod (k, cyc); return j < len ? j : cyc - j; }
            case random:   return int (hash01 (std::uint32_t (k) * 40503u + 77u) * 0.999f * len);
            default:       return mod (k, len);
        }
    }
    KeyList keys; GatedNote cur; int step = -1; bool tiedStep = false;
};
}
