#pragma once
#include "Voice.h"

namespace ondes
{
/** Eight-voice allocation: polyphonic, monophonic and unison, with sustain and stealing. */
class Synth
{
public:
    Synth() { for (int i = 0; i < kVoices; ++i) voices[std::size_t (i)].init (i); }

    void reset() noexcept;
    void noteOn (int ch, int note, float velocity, const ChannelState&, const Context&) noexcept;
    void noteOff (int ch, int note, const Context&) noexcept;
    void setSustain (bool down) noexcept;
    void releaseAll() noexcept;
    void expressionChanged (int ch, const ChannelState& s) noexcept { for (auto& v : voices) if (v.active() && v.channel == ch) v.setExpression (s); }
    void polyPressure (int ch, int note, float v) noexcept { for (auto& x : voices) if (x.matches (ch, note)) x.setPolyPressure (v); }
    void render (const Context& c, float* dl, float* dr, float* wl, float* wr, int n) noexcept
    {
        for (auto& v : voices) v.render (c, dl, dr, wl, wr, n);
    }

    int activeCount() const noexcept { int n = 0; for (auto& v : voices) n += v.active(); return n; }
    double lastNote() const noexcept { return lastPlayed; }
    std::array<Voice, kVoices> voices;

private:
    struct Key { int ch, note; float vel; ChannelState expr; };
    Voice& allocate (const Context&) noexcept;
    void startStack (const Key&, bool legato, const Context&) noexcept;
    bool anyHeld() const noexcept { for (auto& v : voices) if (v.active() && v.keyDown) return true; return false; }

    std::array<Key, 64> stack {};
    int stackSize = 0;
    bool sustain = false;
    double lastPlayed = 60;
    bool havePlayed = false;
    std::uint64_t counter = 0;
};
}
