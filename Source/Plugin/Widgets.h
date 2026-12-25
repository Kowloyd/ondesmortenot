#pragma once
#include "LookAndFeel.h"
#include "PluginProcessor.h"

/** Right-click menu shared by every control: MIDI Learn, clear mapping, reset. */
void showParameterMenu (OndesProcessor&, int paramId, juce::Component& target);
juce::String describeParameter (OndesProcessor&, int paramId);

class Knob final : public juce::Component, public juce::SettableTooltipClient
{
public:
    Knob (OndesProcessor&, int id, const juce::String& label);
    void resized() override;
    void paint (juce::Graphics&) override;
private:
    struct Dial final : juce::Slider
    {
        Dial (OndesProcessor& p, int i) : proc (p), id (i) {}
        void mouseDown (const juce::MouseEvent& e) override { if (e.mods.isPopupMenu()) showParameterMenu (proc, id, *this); else juce::Slider::mouseDown (e); }
        void mouseEnter (const juce::MouseEvent& e) override { juce::Slider::mouseEnter (e); getParentComponent()->repaint(); }
        void mouseExit (const juce::MouseEvent& e) override { juce::Slider::mouseExit (e); getParentComponent()->repaint(); }
        void mouseUp (const juce::MouseEvent& e) override { juce::Slider::mouseUp (e); getParentComponent()->repaint(); }
        void valueChanged() override { if (auto* p = getParentComponent()) p->repaint(); }
        OndesProcessor& proc; int id;
    } dial;
    juce::String text;
    juce::AudioProcessorValueTreeState::SliderAttachment attach;
};

class Fader final : public juce::Slider
{
public:
    Fader (OndesProcessor&, int id, bool vertical);
    void mouseDown (const juce::MouseEvent& e) override { if (e.mods.isPopupMenu()) showParameterMenu (proc, id, *this); else juce::Slider::mouseDown (e); }
    juce::String getTooltip() override { return describeParameter (proc, id); }
private:
    OndesProcessor& proc; int id;
    juce::AudioProcessorValueTreeState::SliderAttachment attach;
};

class Choice final : public juce::ComboBox
{
public:
    Choice (OndesProcessor&, int id);
    void mouseDown (const juce::MouseEvent& e) override { if (e.mods.isPopupMenu()) showParameterMenu (proc, id, *this); else juce::ComboBox::mouseDown (e); }
    juce::String getTooltip() override { return describeParameter (proc, id); }
private:
    static juce::ComboBox& fill (juce::ComboBox&, OndesProcessor&, int id);
    OndesProcessor& proc; int id;
    juce::AudioProcessorValueTreeState::ComboBoxAttachment attach;
};

class Switch final : public juce::ToggleButton
{
public:
    Switch (OndesProcessor&, int id, const juce::String& label);
    void mouseDown (const juce::MouseEvent& e) override { if (e.mods.isPopupMenu()) showParameterMenu (proc, id, *this); else juce::ToggleButton::mouseDown (e); }
    juce::String getTooltip() override { return describeParameter (proc, id); }
private:
    OndesProcessor& proc; int id;
    juce::AudioProcessorValueTreeState::ButtonAttachment attach;
};

/** Segmented selector: every choice visible, one lit. */
class Selector final : public juce::Component, public juce::SettableTooltipClient
{
public:
    Selector (OndesProcessor&, int id, bool vertical);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    OndesProcessor& proc; int id; bool vertical;
    juce::StringArray items; int value = 0;
    juce::ParameterAttachment attach;
};

/** Panel with a title, an optional power switch and rows of evenly weighted controls. It dims while it cannot be heard. */
class Section : public juce::Component, private juce::Timer
{
public:
    Section (OndesProcessor&, const juce::String& title, int powerId = -1);

    Section& accent (juce::Colour c) { setColour (juce::Slider::rotarySliderFillColourId, c); return *this; }
    Section& tint (juce::Colour c) { owned.back()->setColour (juce::Slider::rotarySliderFillColourId, c); return *this; }
    /** Extra condition, on top of the power switch, for this panel to be audible. */
    Section& audibleWhen (std::function<bool()> f) { condition = std::move (f); startTimerHz (12); timerCallback(); return *this; }
    Section& row (int height) { rows.push_back ({ height, {} }); return *this; }
    Section& knob (int id, const juce::String& label) { return add (std::make_unique<Knob> (proc, id, label), 1.0f); }
    Section& choice (int id, float weight = 1.0f, const juce::String& caption = {});
    Section& toggle (int id, const juce::String& label, float weight = 1.0f) { return add (std::make_unique<Switch> (proc, id, label), weight); }
    Section& fader (int id, bool vertical, float weight = 1.0f) { return add (std::make_unique<Fader> (proc, id, vertical), weight); }
    Section& text (const juce::String&, float weight = 1.0f, juce::Justification = juce::Justification::centredLeft);
    Section& gap (float weight = 1.0f) { return add (std::make_unique<juce::Component>(), weight); }
    Section& add (std::unique_ptr<juce::Component>, float weight);

    void paint (juce::Graphics&) override;
    void resized() override;
private:
    struct Item { juce::Component* c; float weight; };
    struct Row { int height; std::vector<Item> items; };
    OndesProcessor& proc; juce::String title;
    std::vector<Row> rows;
    std::vector<std::unique_ptr<juce::Component>> owned;
    std::unique_ptr<Switch> power;
    int powerParam = -1; std::function<bool()> condition; float dim = 1.0f;
    void timerCallback() override;
};

/** Small drawing that always reflects the current parameter values. */
class LiveView final : public juce::Component, private juce::Timer
{
public:
    enum Kind { waveform, partialSpectrum, ampEnvelope, timbreEnvelope, lfo1, lfo2, glide, modalSpectrum, arpPattern };
    LiveView (OndesProcessor&, Kind);
    void paint (juce::Graphics&) override;
private:
    void timerCallback() override;
    float v (int id) const { return proc.apvts.getRawParameterValue (ondes::paramInfo (id).id)->load(); }
    OndesProcessor& proc; Kind kind; double hash = -1;
};

/** Names of the harmonic structures; the light sits where Morph stands, a click jumps there. */
class StructureStrip final : public juce::Component
{
public:
    explicit StructureStrip (OndesProcessor&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    float value = 0; juce::ParameterAttachment attach;
};

/** The Ribbon: continuous pitch under the finger, with ring, scale marks and the sounding position. */
class RibbonView final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit RibbonView (OndesProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override { background = {}; }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
private:
    void timerCallback() override;
    void moveTo (float x);
    juce::Rectangle<float> strip() const { return getLocalBounds().toFloat().reduced (16.0f, 0).withTrimmedTop (4.0f).withTrimmedBottom (22.0f); }
    OndesProcessor& proc; juce::Image background; float shown = 0; int lastState = -1; bool dragging = false;
};

/** Playable keyboard. Notes reach the engine through a lock-free queue; lamps show what sounds. */
class KeyboardView final : public juce::Component, private juce::Timer
{
public:
    explicit KeyboardView (OndesProcessor&);
    ~KeyboardView() override { release(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent& e) override { press (e); }
    void mouseDrag (const juce::MouseEvent& e) override { press (e); }
    void mouseUp (const juce::MouseEvent&) override { release(); }
private:
    static constexpr int lowest = 36, highest = 96;
    void timerCallback() override;
    void press (const juce::MouseEvent&);
    void release();
    int noteAt (juce::Point<float>) const;
    juce::Rectangle<float> keyArea (int note) const;
    static bool isBlack (int n) { return (0x54A >> (n % 12)) & 1; }
    OndesProcessor& proc; int down = -1; std::array<float, 128> glow {};
};
