#pragma once
#include "Effects.h"
#include "Sequencers.h"
#include "Synth.h"

namespace ondes
{
struct Transport { bool hasHost = false, playing = false; double ppq = 0, bpm = 120; };

/** MIDI Learn: one parameter per controller, with its own range and response curve. */
struct CcSlot
{
    std::atomic<int> param { -1 };
    std::atomic<float> lo { 0 }, hi { 1 }, shape { 0 }; // normalised range, curve -1..1
};

/** The complete instrument. No JUCE, no locks, no allocation outside prepare(). */
class Engine
{
public:
    Engine();
    void prepare (double sampleRate, int maxBlock);
    void reset() noexcept;

    /** Real-world value. A change made here always wins over an earlier learned-CC value. */
    void setParam (int id, float value) noexcept { if (value != hostValue[id]) { hostValue[id] = value; raw[id] = value; } }
    float param (int id) const noexcept { return raw[id]; }

    /** right may be null for a mono bus. Events must be sorted by position. */
    void process (float* left, float* right, int n, const MidiEvent* events, int numEvents, const Transport&) noexcept;

    /** Release every note and kill all tails (thread-safe). */
    void panic() noexcept { panicRequest.store (true, std::memory_order_release); }

    std::array<CcSlot, 128> cc;
    std::atomic<int> learnParam { -1 };           // >= 0: the next controller is bound to this parameter
    /** Audio thread -> message thread: learned CC movements, so the host and GUI can follow. */
    struct CcMove { int param; float value; };
    bool popCcMove (CcMove&) noexcept;
    std::atomic<int> lastBoundCc { -1 };

    // Read-only telemetry for the lamps and meters
    std::array<std::atomic<float>, kVoices> voiceLevel {};
    std::array<std::atomic<float>, kVoices> voicePitch {};
    std::atomic<float> meterL { 0 }, meterR { 0 }, ribbonPitch { 0 }, ribbonShown { 0 };
    std::atomic<int> seqStep { -1 }, heldVoices { 0 }, midiTick { 0 };

    const Synth& getSynth() const noexcept { return synth; }

private:
    void handle (const MidiEvent&) noexcept;
    void controller (int ch, int num, int value) noexcept;
    void playNote (int ch, int note, float vel) noexcept;
    void stopNote (int ch, int note) noexcept;
    void synthOn (int ch, int note, float vel) noexcept;
    void synthOff (int ch, int note) noexcept;
    void sustainChanged (bool) noexcept;
    void watchSwitches() noexcept;
    void runClocks() noexcept;
    int renderLimit (int n) const noexcept;
    void renderChunk (float* l, float* r, int n) noexcept;
    void smoothParams (int n) noexcept;
    RibbonEngine::Input ribbonInput() const noexcept;
    void allOff() noexcept;
    int num (int id) const noexcept { return int (raw[id] + 0.5f); }
    bool on (int id) const noexcept { return raw[id] > 0.5f; }
    bool mpe() const noexcept { return num (P::midiMode) == 1; }
    Arpeggiator::Settings arpSettings() const noexcept { return { num (P::arMode), num (P::arOct), raw[P::arGate], on (P::arRetrig), on (P::arHold) }; }
    bool seqTakesKeys() const noexcept { return on (P::sqOn) && num (P::sqPlay) == 0; }
    void pushCcMove (int param, float value) noexcept;

    double sr = 48000; int chunk = 16; bool prepared = false;
    float raw[P::count] {}, hostValue[P::count] {}, smooth[P::count] {};
    bool snap = true;
    Context ctx {};
    GlobalExpression global;
    ChannelState channels[18];
    float wheelT = 0, exprT = 1, timbreT = 0, afterT = 0, bendT = 0, masterBend = 0, pbNorm = 0;
    int rpnMembers = -1, rpnBend = -1, membersSeen = -1, bendSeen = -1; // set by MCM / RPN 0

    Synth synth;
    RibbonEngine ribbon;
    ModalResonator bus;
    int busCount = 0; float busGate = 0;
    Arpeggiator arp;
    StepSequencer seq;
    Effects fx;
    Transport transport; double freeBeats = 0;
    bool wasArp = false, wasSeq = false, wasHold = false, wasPlayTouch = false, hostRuns = false;
    int wasMidiMode = 0, wasVoiceMode = 0, wasSeqPlay = 0, ribbonNote = 60;
    double dcX[2] {}, dcY[2] {};
    std::atomic<bool> panicRequest { false };

    std::array<CcMove, 256> ring {}; std::atomic<unsigned> ringW { 0 }, ringR { 0 };
};
}
