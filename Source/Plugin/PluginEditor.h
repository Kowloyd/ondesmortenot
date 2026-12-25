#pragma once
#include "Panels.h"

class OndesEditor final : public juce::AudioProcessorEditor, private juce::Timer, private juce::ChangeListener
{
public:
    static constexpr int baseWidth = 1100, baseHeight = 760;
    explicit OndesEditor (OndesProcessor&);
    ~OndesEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int numTabs = 8;
    void showTab (int);
    void showBrowser (bool);

private:
    struct Canvas final : juce::Component { explicit Canvas (OndesEditor& e) : owner (e) {} void paint (juce::Graphics& g) override { owner.paintCanvas (g); } OndesEditor& owner; };
    void paintCanvas (juce::Graphics&);
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override { updatePresetName(); }
    void updatePresetName();
    void setScale (float);

    OndesProcessor& proc;
    OndesLookAndFeel lnf;
    Canvas canvas { *this };
    std::array<std::unique_ptr<juce::Component>, numTabs> pages;
    std::array<std::unique_ptr<juce::TextButton>, numTabs> tabs;
    PresetBrowser browser;
    juce::TextButton previous { "<" }, next { ">" }, presetName, size, panic { "Silence" };
    Selector midiMode; Knob master;
    Switch ribbonHold; Choice ribbonUse, ribbonQuant; Knob ribbonRange, ribbonGlide;
    RibbonView ribbon; KeyboardView keyboard;
    juce::TooltipWindow tips { this, 700 };
    int tab = 0; float lamps[8] {}, meter[2] {}; juce::String notice; int noticeTicks = 0; bool wasLearning = false;
};
