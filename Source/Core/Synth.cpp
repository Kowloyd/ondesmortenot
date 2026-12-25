#include "Synth.h"

namespace ondes
{
void Synth::reset() noexcept
{
    for (auto& v : voices) v.reset();
    stackSize = 0; sustain = false; havePlayed = false; lastPlayed = 60;
}

void Synth::releaseAll() noexcept
{
    for (auto& v : voices) if (v.active()) v.release();
    stackSize = 0;
}

Voice& Synth::allocate (const Context& c) noexcept
{
    for (auto& v : voices) if (! v.active()) return v;

    // 1st choice: a voice that is already fading. Otherwise follow the user's stealing rule.
    Voice* best = nullptr;
    for (auto& v : voices) if (! v.held() && (best == nullptr || v.level() < best->level())) best = &v;
    if (best != nullptr) return *best;

    const int mode = c.num (P::stealMode);
    const Voice* keep = nullptr;
    if (mode >= 2)
        for (auto& v : voices)
            if (keep == nullptr || (mode == 2 ? v.note < keep->note : v.note > keep->note)) keep = &v;
    for (auto& v : voices)
    {
        if (&v == keep) continue;
        if (best == nullptr) best = &v;
        else if (mode == 1 ? v.level() < best->level() : v.age < best->age) best = &v;
    }
    return *best;
}

void Synth::noteOn (int ch, int note, float vel, const ChannelState& e, const Context& c) noexcept
{
    const int mode = c.num (P::voiceMode);
    const Key key { ch, note, vel, e };

    if (mode == 0)
    {
        const bool legatoNow = anyHeld();
        for (auto& v : voices) if (v.matches (ch, note)) v.keyUp (false); // re-struck key: old note rings out
        NoteStart s;
        s.ch = ch; s.note = note; s.velocity = vel; s.expr = e;
        s.glide = havePlayed && c.on (P::gOn) && c.on (P::gPoly) && (legatoNow || ! c.on (P::gLegato));
        s.fromPitch = lastPlayed;
        auto& v = allocate (c);
        v.age = ++counter;
        v.start (s, c);
    }
    else
    {
        const bool legatoNow = stackSize > 0;
        for (int i = 0; i < stackSize; ++i)
            if (stack[std::size_t (i)].note == note && stack[std::size_t (i)].ch == ch)
            {
                std::copy (stack.begin() + i + 1, stack.begin() + stackSize, stack.begin() + i);
                --stackSize; break;
            }
        if (stackSize == int (stack.size())) { std::copy (stack.begin() + 1, stack.end(), stack.begin()); --stackSize; }
        stack[std::size_t (stackSize++)] = key;
        startStack (key, legatoNow, c);
    }
    lastPlayed = note;
    havePlayed = true;
}

void Synth::startStack (const Key& k, bool legatoNow, const Context& c) noexcept
{
    const bool uni = c.num (P::voiceMode) == 2;
    const int count = uni ? std::clamp (c.num (P::uniVoices), 2, kVoices) : 1;
    const bool glide = havePlayed && c.on (P::gOn) && (legatoNow || ! c.on (P::gLegato));

    int sounding = 0;
    for (int i = 0; i < count; ++i) sounding += voices[std::size_t (i)].active();
    if (legatoNow && c.on (P::legato) && sounding == count)
    {
        ++counter;
        for (int i = 0; i < count; ++i) { voices[std::size_t (i)].age = counter; voices[std::size_t (i)].retarget (k.ch, k.note, glide, k.expr, c); }
        return;
    }
    for (int i = count; i < kVoices; ++i) if (voices[std::size_t (i)].active()) voices[std::size_t (i)].release();
    ++counter;
    for (int i = 0; i < count; ++i)
    {
        auto& v = voices[std::size_t (i)];
        NoteStart s;
        s.ch = k.ch; s.note = k.note; s.velocity = k.vel; s.expr = k.expr;
        s.glide = glide;
        s.fromPitch = v.active() ? v.glidePitch() : lastPlayed;
        if (uni)
        {
            const float x = 2.0f * i / (count - 1) - 1.0f;
            s.detune = x * c.raw[P::uniDetune] * 0.01f;
            s.pan = ((i & 1) ? -x : x) * c.raw[P::uniSpread];
            s.gain = 1.25f / std::sqrt (float (count));
        }
        v.age = counter;
        v.start (s, c);
    }
}

void Synth::noteOff (int ch, int note, const Context& c) noexcept
{
    if (c.num (P::voiceMode) == 0)
    {
        for (auto& v : voices) if (v.matches (ch, note)) v.keyUp (sustain);
        return;
    }
    for (int i = 0; i < stackSize; ++i)
    {
        if (stack[std::size_t (i)].note != note || stack[std::size_t (i)].ch != ch) continue;
        const bool wasTop = i == stackSize - 1;
        std::copy (stack.begin() + i + 1, stack.begin() + stackSize, stack.begin() + i);
        --stackSize;
        if (! wasTop) return;
        if (stackSize > 0)
        {
            const Key k = stack[std::size_t (stackSize - 1)];
            startStack (k, true, c);
            lastPlayed = k.note;
        }
        else
            for (auto& v : voices) if (v.active() && v.keyDown) v.keyUp (sustain);
        return;
    }
}

void Synth::setSustain (bool down) noexcept
{
    sustain = down;
    if (! down) for (auto& v : voices) if (v.active() && v.sustained) v.release();
}
}
