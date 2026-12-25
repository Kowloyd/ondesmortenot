#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

struct Faces;

namespace look
{
// One dark palette. Every engine has its own light, used for its knobs, its display and its mixer strip.
const juce::Colour bg { 0xff0e0f12 }, bar { 0xff15161a }, surface { 0xff1b1c21 }, raised { 0xff272930 }, field { 0xff101115 }, line { 0xff33353d },
                   text { 0xffe9e5dc }, textDim { 0xff9c9a94 }, amber { 0xfff0b254 }, coral { 0xffe8785a }, ice { 0xff74c3cf };

juce::Font regular (float height);
juce::Font medium (float height);
juce::Font display (float height); // the serif of the name plate

void lamp (juce::Graphics&, juce::Rectangle<float>, float brightness, juce::Colour);
}

class OndesLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    OndesLookAndFeel();
    ~OndesLookAndFeel() override;
    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float min, float max, juce::Slider::SliderStyle, juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override { return 7; }
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int, int, int, int, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return look::regular (13.5f); }
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Font getPopupMenuFont() override { return look::regular (14.5f); }
    void drawPopupMenuBackground (juce::Graphics&, int w, int h) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return look::medium (13.5f); }
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;
    juce::Font getSliderPopupFont (juce::Slider&) override { return look::medium (13.5f); }
    void drawTooltip (juce::Graphics&, const juce::String&, int w, int h) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
private:
    std::unique_ptr<juce::SharedResourcePointer<Faces>> faces; // keeps the typefaces alive while any editor is open
};
