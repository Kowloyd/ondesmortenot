#pragma once
#include "Engine.h"
#include "PresetManager.h"
#include <juce_audio_utils/juce_audio_utils.h>

class OndesProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    explicit OndesProcessor (juce::File presetFolder = {});
    ~OndesProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override { engine.panic(); }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    bool supportsMPE() const override { return true; }
    double getTailLengthSeconds() const override { return 20.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return presets.currentName(); }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    /** Lock-free path from the on-screen keyboard to the audio thread. */
    void guiNote (int note, bool on, float velocity);

    juce::RangedAudioParameter* param (int id) const { return ranged[(size_t) id]; }
    void beginLearn (int id) { engine.learnParam = id; }
    void clearMapping (int id);
    int ccFor (int id) const;

    juce::AudioProcessorValueTreeState apvts;
    ondes::Engine engine;
    PresetManager presets;
    float uiScale = 1.0f;

    /** Moves everything the audio thread has queued for the message thread. Normally called by the timer. */
    void flushToMessageThread();

private:
    void timerCallback() override { flushToMessageThread(); }
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    std::array<std::atomic<float>*, ondes::P::count> values {};
    std::array<juce::RangedAudioParameter*, ondes::P::count> ranged {};
    std::array<ondes::MidiEvent, 4096> events {};
    juce::AbstractFifo guiFifo { 256 };
    std::array<ondes::MidiEvent, 256> guiEvents {};
    bool wasHolding = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OndesProcessor)
};
