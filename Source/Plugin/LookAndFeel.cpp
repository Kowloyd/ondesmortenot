#include "LookAndFeel.h"
#include "BinaryData.h"

// The fonts travel inside the plug-in, so the panel looks the same on every platform.
struct Faces
{
    juce::Typeface::Ptr regular = juce::Typeface::createSystemTypefaceFor (Assets::FiraSansRegular_ttf, Assets::FiraSansRegular_ttfSize);
    juce::Typeface::Ptr medium = juce::Typeface::createSystemTypefaceFor (Assets::FiraSansMedium_ttf, Assets::FiraSansMedium_ttfSize);
    juce::Typeface::Ptr display = juce::Typeface::createSystemTypefaceFor (Assets::CrimsonTextSemiBold_ttf, Assets::CrimsonTextSemiBold_ttfSize);
};

namespace
{
juce::Font make (const juce::Typeface::Ptr& t, float h) { return juce::Font (juce::FontOptions (t).withHeight (h)); }
juce::Colour accentOf (const juce::Component& c) { return c.findColour (juce::Slider::rotarySliderFillColourId, true); }
}

juce::Font look::regular (float h) { const juce::SharedResourcePointer<Faces> f; return make (f->regular, h); }
juce::Font look::medium (float h) { const juce::SharedResourcePointer<Faces> f; return make (f->medium, h); }
juce::Font look::display (float h) { const juce::SharedResourcePointer<Faces> f; return make (f->display, h); }

void look::lamp (juce::Graphics& g, juce::Rectangle<float> r, float b, juce::Colour c)
{
    b = juce::jlimit (0.0f, 1.0f, b);
    if (b > 0.02f)
    {
        const auto m = r.getCentre(); const float R = r.getWidth() * 1.3f;
        g.setGradientFill (juce::ColourGradient (c.withAlpha (0.45f * b), m.x, m.y, c.withAlpha (0.0f), m.x + R, m.y, true));
        g.fillEllipse (juce::Rectangle<float> (2 * R, 2 * R).withCentre (m));
    }
    g.setColour (line.interpolatedWith (c, b));
    g.fillEllipse (r);
}

OndesLookAndFeel::OndesLookAndFeel() : faces (std::make_unique<juce::SharedResourcePointer<Faces>>())
{
    using namespace look;
    setColour (juce::Slider::rotarySliderFillColourId, amber);
    setColour (juce::PopupMenu::backgroundColourId, raised);
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::headerTextColourId, textDim);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, amber);
    setColour (juce::PopupMenu::highlightedTextColourId, bg);
    setColour (juce::ComboBox::textColourId, text);
    setColour (juce::TextButton::textColourOffId, text);
    setColour (juce::TextButton::textColourOnId, bg);
    setColour (juce::ToggleButton::textColourId, text);
    setColour (juce::TextEditor::backgroundColourId, field);
    setColour (juce::TextEditor::textColourId, text);
    setColour (juce::TextEditor::highlightColourId, amber.withAlpha (0.35f));
    setColour (juce::TextEditor::highlightedTextColourId, text);
    setColour (juce::TextEditor::outlineColourId, line);
    setColour (juce::TextEditor::focusedOutlineColourId, amber);
    setColour (juce::CaretComponent::caretColourId, amber);
    setColour (juce::ListBox::backgroundColourId, field);
    setColour (juce::ScrollBar::thumbColourId, textDim.withAlpha (0.6f));
    setColour (juce::BubbleComponent::backgroundColourId, raised);
    setColour (juce::BubbleComponent::outlineColourId, line);
    setColour (juce::TooltipWindow::textColourId, text);
    setColour (juce::ResizableWindow::backgroundColourId, bg);
}
OndesLookAndFeel::~OndesLookAndFeel() = default;

juce::Typeface::Ptr OndesLookAndFeel::getTypefaceForFont (const juce::Font& f)
{
    if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName()) return f.isBold() ? (*faces)->medium : (*faces)->regular;
    return LookAndFeel_V4::getTypefaceForFont (f);
}

void OndesLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s)
{
    using namespace look;
    const float size = (float) juce::jmin (w, h), cx = (float) x + (float) w * 0.5f, cy = (float) y + (float) h * 0.5f, r = size * 0.5f - 2.0f;
    const bool hot = s.isMouseOverOrDragging();
    const auto accent = accentOf (s);
    const float a = start + pos * (end - start);
    const bool bipolar = s.getMinimum() < 0 && s.getMaximum() > 0;
    const float from = bipolar ? start + (float) s.valueToProportionOfLength (0.0) * (end - start) : start;

    juce::Path track, value;
    const juce::PathStrokeType stroke (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    track.addCentredArc (cx, cy, r, r, 0, start, end, true);
    g.setColour (line); g.strokePath (track, stroke);
    if (std::abs (a - from) > 0.01f)
    {
        value.addCentredArc (cx, cy, r, r, 0, juce::jmin (from, a), juce::jmax (from, a), true);
        g.setColour (accent); g.strokePath (value, stroke);
    }
    const float k = r - 6.0f;
    g.setGradientFill (juce::ColourGradient (juce::Colour (hot ? 0xff4a4d57 : 0xff3d4049), cx, cy - k, juce::Colour (0xff22242a), cx, cy + k, false));
    g.fillEllipse (cx - k, cy - k, 2 * k, 2 * k);
    g.setColour (juce::Colours::white.withAlpha (0.08f)); g.drawEllipse (cx - k + 0.5f, cy - k + 0.5f, 2 * k - 1, 2 * k - 1, 1.0f);
    juce::Path p; p.addRoundedRectangle (-1.25f, -k + 2.5f, 2.5f, k * 0.52f, 1.25f);
    g.setColour (text); g.fillPath (p, juce::AffineTransform::rotation (a).translated (cx, cy));
}

void OndesLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle style, juce::Slider& s)
{
    using namespace look;
    const juce::Rectangle<float> b ((float) x, (float) y, (float) w, (float) h);
    const bool vertical = style == juce::Slider::LinearVertical, bipolar = s.getMinimum() < 0 && s.getMaximum() > 0;
    const auto accent = accentOf (s);
    const float zero = bipolar ? (float) s.valueToProportionOfLength (0.0) : 0.0f;
    const auto slot = vertical ? b.withSizeKeepingCentre (4.0f, b.getHeight()) : b.withSizeKeepingCentre (b.getWidth(), 4.0f);
    g.setColour (line); g.fillRoundedRectangle (slot, 2.0f);
    g.setColour (accent);
    if (vertical) { const float z = b.getBottom() - zero * b.getHeight(); g.fillRoundedRectangle (slot.withTop (juce::jmin (z, pos)).withBottom (juce::jmax (z, pos)), 2.0f); }
    else { const float z = b.getX() + zero * b.getWidth(); g.fillRoundedRectangle (slot.withLeft (juce::jmin (z, pos)).withRight (juce::jmax (z, pos)), 2.0f); }
    const auto cap = vertical ? juce::Rectangle<float> (juce::jmin (22.0f, b.getWidth()), 8.0f).withCentre ({ b.getCentreX(), pos }) : juce::Rectangle<float> (8.0f, 18.0f).withCentre ({ pos, b.getCentreY() });
    g.setColour (surface); g.fillRoundedRectangle (cap.expanded (1.5f), 4.0f);
    g.setColour (s.isMouseOverOrDragging() ? juce::Colours::white : text); g.fillRoundedRectangle (cap, 3.0f);
}

void OndesLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& c)
{
    using namespace look;
    const auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    const bool over = c.isMouseOver (true);
    g.setColour (over ? raised : field); g.fillRoundedRectangle (r, 5.0f);
    g.setColour (line); g.drawRoundedRectangle (r, 5.0f, 1.0f);
    const float ax = (float) w - 13.0f, ay = (float) h * 0.5f;
    juce::Path p; p.startNewSubPath (ax - 3.5f, ay - 1.8f); p.lineTo (ax, ay + 1.8f); p.lineTo (ax + 3.5f, ay - 1.8f);
    g.setColour (over ? text : textDim); g.strokePath (p, juce::PathStrokeType (1.5f));
}
void OndesLookAndFeel::positionComboBoxText (juce::ComboBox& c, juce::Label& l) { l.setBounds (5, 0, c.getWidth() - 26, c.getHeight()); l.setFont (getComboBoxFont (c)); l.setMinimumHorizontalScale (0.8f); }

void OndesLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int w, int h) { g.fillAll (look::raised); g.setColour (look::line.brighter (0.2f)); g.drawRect (0, 0, w, h, 1); }

void OndesLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    using namespace look;
    if (b.getComponentID() == "tab") // tabs are text with a light under the open one
    {
        if (b.getToggleState()) { g.setColour (amber); g.fillRoundedRectangle (b.getLocalBounds().toFloat().removeFromBottom (3.0f).reduced (10.0f, 0), 1.5f); }
        else if (over) { g.setColour (line); g.fillRoundedRectangle (b.getLocalBounds().toFloat().removeFromBottom (3.0f).reduced (10.0f, 0), 1.5f); }
        return;
    }
    const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (b.getToggleState() ? amber : (down ? line : (over ? raised.brighter (0.12f) : raised))); g.fillRoundedRectangle (r, 5.0f);
}

void OndesLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool)
{
    using namespace look;
    const bool on = b.getToggleState();
    const juce::Rectangle<float> r (1.0f, ((float) b.getHeight() - 14.0f) * 0.5f, 25.0f, 14.0f);
    g.setColour (on ? accentOf (b) : (over ? line.brighter (0.2f) : line)); g.fillRoundedRectangle (r, 7.0f);
    g.setColour (on ? bg : textDim); g.fillEllipse (juce::Rectangle<float> (10, 10).withCentre ({ on ? r.getRight() - 7.0f : r.getX() + 7.0f, r.getCentreY() }));
    if (b.getButtonText().isEmpty()) return;
    g.setFont (regular (13.5f)); g.setColour (on ? text : textDim);
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft (33), juce::Justification::centredLeft, 1, 0.8f);
}

juce::Rectangle<int> OndesLookAndFeel::getTooltipBounds (const juce::String& t, juce::Point<int> p, juce::Rectangle<int> area)
{
    return juce::Rectangle<int> (p.x + 12, p.y + 18, juce::GlyphArrangement::getStringWidthInt (look::regular (13.5f), t) + 20, 26).constrainedWithin (area);
}
void OndesLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& t, int w, int h)
{
    g.fillAll (look::raised); g.setColour (look::line.brighter (0.2f)); g.drawRect (0, 0, w, h, 1);
    g.setColour (look::text); g.setFont (look::regular (13.5f)); g.drawText (t, 0, 0, w, h, juce::Justification::centred);
}
