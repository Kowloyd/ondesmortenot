#include "Widgets.h"

using namespace ondes;
using namespace look;

juce::String describeParameter (OndesProcessor& p, int id)
{
    juce::String t = p.param (id)->getName (64) + ": " + p.param (id)->getCurrentValueAsText();
    if (const int cc = p.ccFor (id); cc >= 0) t << "   (CC " << cc << ")";
    return t;
}

void showParameterMenu (OndesProcessor& p, int id, juce::Component& target)
{
    juce::PopupMenu m;
    const int cc = p.ccFor (id);
    m.addSectionHeader (p.param (id)->getName (64));
    m.addItem ("MIDI Learn", [&p, id] { p.beginLearn (id); });
    m.addItem (cc >= 0 ? "Clear mapping (CC " + juce::String (cc) + ")" : juce::String ("Clear mapping"), cc >= 0, false, [&p, id] { p.clearMapping (id); });
    m.addSeparator();
    m.addItem ("Reset to default", [&p, id] { auto* q = p.param (id); q->beginChangeGesture(); q->setValueNotifyingHost (q->getDefaultValue()); q->endChangeGesture(); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target));
}

// ------------------------------------------------------------------------------------------- Knob
Knob::Knob (OndesProcessor& p, int id, const juce::String& label) : dial (p, id), text (label), attach (p.apvts, paramInfo (id).id, dial)
{
    dial.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    dial.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    dial.setDoubleClickReturnValue (true, paramInfo (id).def);
    dial.setTitle (p.param (id)->getName (64));
    addAndMakeVisible (dial);
}
void Knob::resized()
{
    auto r = getLocalBounds();
    const int s = juce::jmin (r.getHeight() > 100 ? 76 : 54, r.getWidth(), r.getHeight() - 17);
    dial.setBounds (r.withSizeKeepingCentre (s, s + 17).removeFromTop (s));
}
void Knob::paint (juce::Graphics& g) // the label turns into the value while the knob is in use
{
    const bool live = dial.isMouseOverOrDragging();
    g.setColour (live ? findColour (juce::Slider::rotarySliderFillColourId, true) : textDim); g.setFont (live ? medium (12.5f) : regular (12.5f));
    g.drawFittedText (live ? dial.proc.param (dial.id)->getCurrentValueAsText() : text, 0, dial.getBottom() + 1, getWidth(), 16, juce::Justification::centred, 1, 0.75f);
}

Fader::Fader (OndesProcessor& p, int i, bool vertical) : proc (p), id (i), attach (p.apvts, paramInfo (i).id, *this)
{
    setSliderStyle (vertical ? juce::Slider::LinearVertical : juce::Slider::LinearHorizontal);
    setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    setPopupDisplayEnabled (true, false, nullptr);
    setDoubleClickReturnValue (true, paramInfo (i).def);
    setTitle (p.param (i)->getName (64));
}

juce::ComboBox& Choice::fill (juce::ComboBox& c, OndesProcessor& p, int id) { c.addItemList (p.param (id)->getAllValueStrings(), 1); return c; }
Choice::Choice (OndesProcessor& p, int i) : proc (p), id (i), attach (p.apvts, paramInfo (i).id, fill (*this, p, i)) { setTitle (p.param (i)->getName (64)); setScrollWheelEnabled (false); }

Switch::Switch (OndesProcessor& p, int i, const juce::String& label) : proc (p), id (i), attach (p.apvts, paramInfo (i).id, *this) { setButtonText (label); setTitle (p.param (i)->getName (64)); }

Selector::Selector (OndesProcessor& p, int i, bool v)
    : proc (p), id (i), vertical (v), items (p.param (i)->getAllValueStrings()), attach (*p.param (i), [this] (float x) { value = juce::roundToInt (x); repaint(); })
{
    attach.sendInitialUpdate();
    setTooltip (p.param (i)->getName (64));
}
void Selector::paint (juce::Graphics& g)
{
    const int n = items.size();
    g.setColour (field); g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
    for (int i = 0; i < n; ++i)
    {
        const auto r = (vertical ? juce::Rectangle<int> (0, i * getHeight() / n, getWidth(), getHeight() / n) : juce::Rectangle<int> (i * getWidth() / n, 0, getWidth() / n, getHeight())).reduced (2);
        if (i == value) { g.setColour (findColour (juce::Slider::rotarySliderFillColourId, true)); g.fillRoundedRectangle (r.toFloat(), 5.0f); }
        g.setColour (i == value ? bg : textDim); g.setFont (medium (13.5f));
        g.drawFittedText (items[i], r, juce::Justification::centred, 1, 0.8f);
    }
}
void Selector::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { showParameterMenu (proc, id, *this); return; }
    const int n = items.size();
    attach.setValueAsCompleteGesture ((float) juce::jlimit (0, n - 1, vertical ? e.y * n / juce::jmax (1, getHeight()) : e.x * n / juce::jmax (1, getWidth())));
}

// ------------------------------------------------------------------------------------------- Section
Section::Section (OndesProcessor& p, const juce::String& t, int powerId) : proc (p), title (t), powerParam (powerId)
{
    if (powerId >= 0) { power = std::make_unique<Switch> (p, powerId, juce::String()); addAndMakeVisible (*power); startTimerHz (12); }
}
void Section::timerCallback()
{
    const bool on = (powerParam < 0 || proc.apvts.getRawParameterValue (paramInfo (powerParam).id)->load() > 0.5f) && (! condition || condition());
    const float d = on ? 1.0f : 0.5f;
    if (juce::exactlyEqual (d, dim)) return;
    dim = d;
    for (auto& c : owned) c->setAlpha (d);
    repaint();
}
Section& Section::add (std::unique_ptr<juce::Component> c, float w)
{
    jassert (! rows.empty());
    addAndMakeVisible (*c); rows.back().items.push_back ({ c.get(), w }); owned.push_back (std::move (c)); return *this;
}
Section& Section::text (const juce::String& s, float w, juce::Justification j)
{
    auto l = std::make_unique<juce::Label> (juce::String(), s);
    l->setFont (regular (13.0f)); l->setJustificationType (j); l->setColour (juce::Label::textColourId, textDim); l->setBorderSize ({ 0, 2, 0, 2 }); l->setMinimumHorizontalScale (0.75f);
    l->setInterceptsMouseClicks (false, false);
    return add (std::move (l), w);
}
Section& Section::choice (int id, float w, const juce::String& caption)
{
    if (caption.isNotEmpty()) text (caption, w * 0.62f, juce::Justification::centredRight);
    return add (std::make_unique<Choice> (proc, id), w);
}
void Section::paint (juce::Graphics& g)
{
    g.setColour (surface); g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
    if (title.isEmpty()) return;
    g.setColour (look::text.withMultipliedAlpha (dim < 1.0f ? 0.6f : 1.0f)); g.setFont (medium (14.5f));
    g.drawText (title, 12, 7, getWidth() - 56, 20, juce::Justification::centredLeft);
}
void Section::resized()
{
    if (power != nullptr) power->setBounds (getWidth() - 38, 7, 28, 20);
    auto area = getLocalBounds().reduced (9, 0).withTrimmedTop (title.isEmpty() ? 6 : 32).withTrimmedBottom (4);
    for (auto& row : rows)
    {
        auto r = area.removeFromTop (row.height);
        float total = 0; for (auto& i : row.items) total += i.weight;
        float x = (float) r.getX();
        for (auto& i : row.items)
        {
            const float w = (float) r.getWidth() * i.weight / juce::jmax (0.01f, total);
            const bool flat = dynamic_cast<juce::ComboBox*> (i.c) != nullptr;
            i.c->setBounds (juce::Rectangle<float> (x, (float) r.getY(), w, (float) r.getHeight()).reduced (3.0f, flat ? 2.0f : 0.0f).toNearestInt());
            x += w;
        }
    }
}

// ------------------------------------------------------------------------------------------- LiveView
LiveView::LiveView (OndesProcessor& p, Kind k) : proc (p), kind (k) { setInterceptsMouseClicks (false, false); startTimerHz (20); }
void LiveView::timerCallback()
{
    if (! isShowing()) return;
    static constexpr std::array<std::array<int, 2>, 9> ranges { { { P::aWave, P::aH8 }, { P::bAmount, P::bMove }, { P::aA, P::aR }, { P::tA, P::tR }, { P::l1Shape, P::l1Fade }, { P::l2Shape, P::l2Fade }, { P::gOn, P::gPoly }, { P::cModel, P::cSize }, { P::arMode, P::arSwing } } };
    double h = 0; for (int i = ranges[(size_t) kind][0]; i <= ranges[(size_t) kind][1]; ++i) h = h * 1.7 + v (i);
    if (! juce::exactlyEqual (h, hash)) { hash = h; repaint(); }
}
void LiveView::paint (juce::Graphics& g)
{
    const auto outer = getLocalBounds().toFloat().reduced (0.5f);
    const auto accent = findColour (juce::Slider::rotarySliderFillColourId, true);
    g.setColour (field); g.fillRoundedRectangle (outer, 5.0f);
    const auto r = outer.reduced (9, 8);
    juce::Path path;
    const auto plot = [&] (int n, auto fn, float lo, float hi)
    {
        for (int i = 0; i <= n; ++i) { const float t = (float) i / (float) n, y = r.getBottom() - (fn (t) - lo) / (hi - lo) * r.getHeight(); if (i == 0) path.startNewSubPath (r.getX(), y); else path.lineTo (r.getX() + t * r.getWidth(), y); }
    };
    if (kind == waveform)
    {
        PureOscillator o; o.start (0, 0);
        float h[8]; for (int i = 0; i < 8; ++i) h[i] = v (P::aH1 + i);
        std::array<float, 256> l {}, q {}; for (int i = 0; i < 256; i += 16) o.render (l.data() + i, q.data() + i, 16, 48000.0 / 128, 48000.0 / 128, 48000, { (int) v (P::aWave), 0, v (P::aPW), h });
        plot (200, [&] (float t) { return l[(size_t) (t * 199)]; }, -1.25f, 1.25f);
    }
    else if (kind == ampEnvelope || kind == timbreEnvelope)
    {
        const int b = kind == ampEnvelope ? P::aA : P::tA;
        const float a = std::sqrt (v (b)), d = std::sqrt (v (b + 1)), s = v (b + 2), rel = std::sqrt (v (b + 3)), sum = juce::jmax (0.8f, (a + d + rel) * 1.3f), hold = sum * 0.23f;
        plot (240, [=] (float t) { const float x = t * sum; if (x < a) return x / juce::jmax (a, 1.0e-4f); if (x < a + d) return s + (1 - s) * std::exp (-4 * (x - a) / d); if (x < a + d + hold) return s; return s * std::exp (-5 * (x - a - d - hold) / juce::jmax (rel, 1.0e-3f)); }, 0, 1.05f);
    }
    else if (kind == lfo1 || kind == lfo2)
    {
        const int s = (int) v (kind == lfo1 ? P::l1Shape : P::l2Shape);
        plot (300, [s] (float t) { return lfoValue (s, t * (s >= 4 ? 6.0 : 2.0), 5); }, -1.1f, 1.1f);
    }
    else if (kind == glide) { const float e = std::exp2 (1.6f * v (P::gCurve)); plot (80, [e] (float t) { return std::pow (t, e); }, 0, 1); }
    else if (kind == partialSpectrum) // the 24 partials exactly as Morph, Harmonics, Balance and Spectrum shape them
    {
        const float m = juce::jlimit (0.0f, 1.0f, v (P::bMorph)) * 4.0f, bright = 0.15f + 2.2f * (1 - v (P::bAmount)) * (1 - v (P::bAmount)), bal = v (P::bBalance);
        const int m0 = juce::jmin (3, (int) m); float a[24], top = 1.0e-4f;
        for (int k = 0; k < 24; ++k)
        {
            a[k] = lerp (HarmonicOscillator::structure (m0, k), HarmonicOscillator::structure (m0 + 1, k), m - (float) m0) * std::exp (-bright * (float) k * 0.55f + v (P::bShape) * 1.1f * std::log ((float) k + 1));
            a[k] *= k == 0 ? 1 - 0.7f * juce::jmax (0.0f, bal) : ((k & 1) == 0 ? 1 - juce::jmax (0.0f, bal) : 1 + juce::jmin (0.0f, bal));
            top = juce::jmax (top, a[k]);
        }
        const float w = r.getWidth() / 24.0f;
        for (int k = 0; k < 24; ++k)
        {
            const float level = juce::jlimit (0.03f, 1.0f, 1.0f + juce::Decibels::gainToDecibels (a[k] / top, -48.0f) / 48.0f);
            g.setColour (accent.withAlpha (0.35f + 0.65f * level)); g.fillRoundedRectangle (r.getX() + w * (float) k + 1, r.getBottom() - level * r.getHeight(), w - 3, level * r.getHeight(), 1.5f);
        }
        return;
    }
    else if (kind == modalSpectrum)
    {
        static constexpr float ratios[3][8] = { { 1, 1.506f, 2, 2.756f, 4.07f, 5.404f, 7.73f, 8.933f }, { 1, 2, 2.32f, 4.25f, 6.63f, 9.38f, 12.2f, 15.4f }, { 1, 2, 3, 4, 5, 6, 7, 8 } };
        const auto& q = ratios[juce::jlimit (0, 2, (int) v (P::cModel))];
        for (int i = 0; i < 8; ++i)
        {
            const float tilt = std::exp ((v (P::cMaterial) - 0.5f) * 1.5f * std::log (q[i])), len = std::pow (1.0f / (1.0f + 0.9f * v (P::cDamp) * v (P::cDamp) * (q[i] - 1)), 0.5f) * juce::jmin (1.0f, tilt * 0.75f);
            const float x = r.getX() + r.getWidth() * (std::log2 (q[i]) + 0.12f) / 4.2f;
            g.setColour (accent.withAlpha (0.18f)); g.fillRoundedRectangle (x - 4, r.getBottom() - r.getHeight() * len, 11, r.getHeight() * len, 3.0f);
            g.setColour (accent); g.fillRoundedRectangle (x, r.getBottom() - r.getHeight() * len, 3.0f, r.getHeight() * len, 1.5f);
        }
        return;
    }
    else if (kind == arpPattern) // two bars of the pattern a held C major triad produces
    {
        const int mode = (int) v (P::arMode), oct = (int) v (P::arOct), total = 3 * oct, chord[] = { 0, 4, 7 };
        const int played[] = { 4, 0, 7 }; juce::Random rng (9);
        for (int k = 0; k < 24; ++k)
        {
            int i = k % total;
            if (mode == 1) i = total - 1 - i;
            else if (mode == 2) { const int len = juce::jmax (1, 2 * total - 2), j = k % len; i = j < total ? j : len - j; }
            else if (mode == 3) i = rng.nextInt (total);
            const float span = (float) (12 * oct - 5);
            const float pitch = (float) ((mode == 4 ? played[i % 3] : chord[i % 3]) + 12 * (i / 3)), w = r.getWidth() / 24.0f;
            const float x = r.getX() + w * ((float) k + ((k & 1) ? 0.5f * v (P::arSwing) : 0.0f)), len = w * v (P::arGate) * ((k & 1) ? 1.0f - 0.5f * v (P::arSwing) : 1.0f + 0.5f * v (P::arSwing));
            g.setColour (accent); g.fillRoundedRectangle (x, r.getBottom() - 8 - pitch / span * (r.getHeight() - 10), juce::jmax (2.0f, len - 1.5f), 6.0f, 2.0f);
        }
        return;
    }
    auto fill = path; const bool centred = kind == waveform || kind == lfo1 || kind == lfo2; const float base = centred ? r.getCentreY() : r.getBottom();
    fill.lineTo (r.getRight(), base); fill.lineTo (r.getX(), base); fill.closeSubPath();
    g.setColour (accent.withAlpha (0.13f)); g.fillPath (fill);
    g.setColour (accent); g.strokePath (path, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

StructureStrip::StructureStrip (OndesProcessor& p) : attach (*p.param (P::bMorph), [this] (float x) { value = x; repaint(); }) { attach.sendInitialUpdate(); }
void StructureStrip::mouseDown (const juce::MouseEvent& e) { attach.setValueAsCompleteGesture ((float) juce::jlimit (0, 4, e.x * 5 / juce::jmax (1, getWidth())) * 0.25f); }
void StructureStrip::paint (juce::Graphics& g)
{
    const char* names[] = { "Flute", "Saw", "Hollow", "Vocal", "Bell" };
    const auto accent = findColour (juce::Slider::rotarySliderFillColourId, true);
    const float w = (float) getWidth() / 5.0f, h = (float) getHeight();
    g.setColour (line); g.fillRoundedRectangle (w * 0.5f, h - 6, w * 4, 2.0f, 1.0f);
    g.setColour (accent); g.fillEllipse (juce::Rectangle<float> (8, 8).withCentre ({ w * (0.5f + 4.0f * value), h - 5 }));
    for (int i = 0; i < 5; ++i)
    {
        const float b = juce::jmax (0.0f, 1.0f - std::abs (value * 4.0f - (float) i));
        g.setColour (textDim.interpolatedWith (text, b)); g.setFont (b > 0.5f ? medium (12.5f) : regular (12.5f));
        g.drawText (names[i], juce::Rectangle<float> (w * (float) i, 0, w, h - 9), juce::Justification::centred);
    }
}

// ------------------------------------------------------------------------------------------- Ribbon
RibbonView::RibbonView (OndesProcessor& p) : proc (p)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTooltip ("Slide for continuous pitch. Play mode sounds its own note, Bend mode moves everything you hold.");
    startTimerHz (60);
}
void RibbonView::timerCallback()
{
    const float range = juce::jmax (1.0f, proc.apvts.getRawParameterValue ("rbRange")->load());
    const float now = juce::jlimit (-1.0f, 1.0f, proc.engine.ribbonPitch.load() / range);
    int state = 0; for (int id : { P::rbQuant, P::rbScale, P::rbRoot, P::rbBase, P::rbUse }) state = state * 31 + (int) proc.apvts.getRawParameterValue (paramInfo (id).id)->load();
    state = state * 101 + juce::roundToInt (range * 10);
    if (state != lastState) { lastState = state; background = {}; repaint(); }
    if (std::abs (now - shown) > 2.0e-4f || dragging) { shown = now; repaint(); }
}
void RibbonView::moveTo (float x)
{
    const auto s = strip();
    proc.param (P::rbPos)->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, (x - s.getX()) / s.getWidth()));
}
void RibbonView::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { showParameterMenu (proc, P::rbPos, *this); return; }
    dragging = true;
    proc.param (P::rbPos)->beginChangeGesture(); proc.param (P::rbTouch)->beginChangeGesture();
    moveTo ((float) e.x);
    proc.param (P::rbTouch)->setValueNotifyingHost (1.0f);
}
void RibbonView::mouseDrag (const juce::MouseEvent& e) { if (dragging) moveTo ((float) e.x); }
void RibbonView::mouseUp (const juce::MouseEvent&)
{
    if (! dragging) return;
    dragging = false;
    proc.param (P::rbTouch)->setValueNotifyingHost (0.0f);
    if (proc.apvts.getRawParameterValue ("rbHold")->load() < 0.5f) proc.param (P::rbPos)->setValueNotifyingHost (0.5f);
    proc.param (P::rbTouch)->endChangeGesture(); proc.param (P::rbPos)->endChangeGesture();
    repaint();
}
void RibbonView::paint (juce::Graphics& g)
{
    const auto s = strip();
    if (background.isNull())
    {
        const float dpi = 2.0f;
        background = juce::Image (juce::Image::ARGB, juce::jmax (1, (int) ((float) getWidth() * dpi)), juce::jmax (1, (int) ((float) getHeight() * dpi)), true);
        juce::Graphics b (background); b.addTransform (juce::AffineTransform::scale (dpi));
        const auto get = [this] (int id) { return proc.apvts.getRawParameterValue (paramInfo (id).id)->load(); };
        const float range = get (P::rbRange); const bool play = get (P::rbUse) > 0.5f; const int base = (int) get (P::rbBase);
        const auto well = s.expanded (10, 3);
        b.setColour (field); b.fillRoundedRectangle (well, 9);
        b.setGradientFill (juce::ColourGradient (juce::Colour (0xff24262c), 0, s.getY(), juce::Colour (0xff17181c), 0, s.getBottom(), false)); b.fillRoundedRectangle (well.reduced (1.5f), 8);
        RibbonEngine::Input in {}; in.quant = 2; in.scale = (int) get (P::rbScale); in.root = (int) get (P::rbRoot); in.range = 1; in.reference = play ? base : 60;
        const int mode = (int) get (P::rbQuant);
        for (int n = -(int) range; n <= (int) range; ++n)
        {
            const float x = s.getCentreX() + (float) n / range * s.getWidth() * 0.5f;
            in.position = (float) n;
            const bool octave = n % 12 == 0, active = mode < 2 || juce::roundToInt (RibbonEngine::target (in)) == n;
            const float len = s.getHeight() * (octave ? 0.62f : (active ? 0.30f : 0.12f));
            b.setColour (octave ? text.withAlpha (0.55f) : text.withAlpha (active ? 0.26f : 0.10f));
            b.fillRoundedRectangle (juce::Rectangle<float> (octave ? 2.0f : 1.4f, len).withCentre ({ x, s.getCentreY() }), 0.7f);
            if (octave || (range <= 14 && n % 2 == 0))
            {
                b.setColour (octave ? text : textDim); b.setFont (regular (12.0f));
                const juce::String t = play ? juce::MidiMessage::getMidiNoteName (base + n, true, true, 4) : (n > 0 ? "+" : "") + juce::String (n);
                b.drawText (t, juce::Rectangle<float> (x - 22, s.getBottom() + 6, 44, 14), juce::Justification::centred);
            }
        }
    }
    g.drawImage (background, getLocalBounds().toFloat());
    const float x = s.getCentreX() + shown * s.getWidth() * 0.5f, cy = s.getCentreY(), mid = s.getCentreX();
    const bool lit = dragging || std::abs (shown) > 0.002f || proc.apvts.getRawParameterValue ("rbTouch")->load() > 0.5f;
    if (lit)
    {
        g.setGradientFill (juce::ColourGradient (amber.withAlpha (0.0f), mid, cy, amber.withAlpha (0.55f), x, cy, false)); // the distance travelled glows
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (mid, x), cy - 2, juce::jmax (mid, x), cy + 2));
        g.setGradientFill (juce::ColourGradient (amber.withAlpha (0.35f), x, cy, amber.withAlpha (0.0f), x + 60, cy, true)); g.fillRect (juce::Rectangle<float> (x - 60, s.getY(), 120, s.getHeight()).getIntersection (s.expanded (8, 0)));
    }
    const juce::Rectangle<float> ring (x - 14, cy - 17, 28, 34);
    g.setColour (bg.withAlpha (0.75f)); g.fillEllipse (ring);
    g.setColour (lit ? amber : text); g.drawEllipse (ring, 3.0f);
    g.fillRoundedRectangle (x - 1, cy - 6, 2, 12, 1);
}
// ------------------------------------------------------------------------------------------- Keyboard
KeyboardView::KeyboardView (OndesProcessor& p) : proc (p) { startTimerHz (30); }
juce::Rectangle<float> KeyboardView::keyArea (int n) const
{
    static constexpr int white[] = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };
    const float w = (float) getWidth() / 36.0f; // C2..B6 + C7
    const float x = w * (float) (white[n % 12] + 7 * (n / 12 - lowest / 12));
    if (! isBlack (n)) return { x, 0, w, (float) getHeight() };
    return { x + w * 0.70f, 0, w * 0.6f, (float) getHeight() * 0.6f };
}
int KeyboardView::noteAt (juce::Point<float> p) const
{
    for (int pass = 0; pass < 2; ++pass)
        for (int n = lowest; n <= highest; ++n) if (isBlack (n) == (pass == 0) && keyArea (n).contains (p)) return n;
    return -1;
}
void KeyboardView::press (const juce::MouseEvent& e)
{
    const int n = noteAt (e.position);
    if (n == down) return;
    const int old = down;
    down = n;
    if (n >= 0) proc.guiNote (n, true, 0.25f + 0.75f * e.position.y / (float) getHeight()); // new note first: legato slides
    if (old >= 0) proc.guiNote (old, false, 0.5f);
    repaint();
}
void KeyboardView::release() { if (down >= 0) proc.guiNote (down, false, 0.5f); down = -1; }
void KeyboardView::timerCallback()
{
    std::array<float, 128> now {};
    for (int i = 0; i < kVoices; ++i)
        if (const float l = proc.engine.voiceLevel[(size_t) i].load(); l > 0.0005f)
        { const int n = juce::jlimit (0, 127, juce::roundToInt (proc.engine.voicePitch[(size_t) i].load())); now[(size_t) n] = juce::jmax (now[(size_t) n], juce::jmin (1.0f, 0.3f + 2.5f * std::sqrt (l))); }
    if (now != glow) { glow = now; repaint(); }
}
void KeyboardView::paint (juce::Graphics& g)
{
    for (int pass = 0; pass < 2; ++pass)
        for (int n = lowest; n <= highest; ++n)
        {
            if (isBlack (n) != (pass == 1)) continue;
            auto r = keyArea (n).reduced (pass == 0 ? 1.0f : 0.0f, 0); const float b = glow[(size_t) n]; const bool d = n == down;
            const auto base = pass == 0 ? juce::Colour (0xff3a3c44) : juce::Colour (0xff111216);
            const auto shape = r.withTrimmedTop (-6);
            if (pass == 1) { g.setColour (bg); g.fillRoundedRectangle (shape.expanded (1.5f), 4.0f); }
            g.setGradientFill (juce::ColourGradient (base.darker (0.25f), 0, 0, d ? base.brighter (0.35f) : base, 0, r.getBottom(), false)); g.fillRoundedRectangle (shape, 4.0f);
            if (b > 0) { g.setGradientFill (juce::ColourGradient (amber.withAlpha (0.10f * b), 0, 0, amber.withAlpha (0.85f * b), 0, r.getBottom(), false)); g.fillRoundedRectangle (shape, 4.0f); }
            if (pass == 0 && n % 12 == 0) { g.setColour (b > 0.4f ? bg : textDim); g.setFont (regular (11.0f)); g.drawText ("C" + juce::String (n / 12 - 1), r.removeFromBottom (17), juce::Justification::centred); }
        }
}
