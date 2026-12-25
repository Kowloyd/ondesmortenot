#include "Panels.h"

using namespace ondes;
using namespace look;

namespace
{
constexpr int K = 72; // height of one knob row

class Page : public juce::Component
{
public:
    explicit Page (OndesProcessor& p) : proc (p) {}
    Section& section (const juce::String& t, juce::Rectangle<int> r, int power = -1)
    {
        parts.push_back ({ std::make_unique<Section> (proc, t, power), r });
        addAndMakeVisible (*parts.back().s);
        return *parts.back().s;
    }
    void resized() override { for (auto& p : parts) p.s->setBounds (p.r); }
private:
    struct Part { std::unique_ptr<Section> s; juce::Rectangle<int> r; };
    OndesProcessor& proc; std::vector<Part> parts;
};

std::unique_ptr<LiveView> view (OndesProcessor& p, LiveView::Kind k) { return std::make_unique<LiveView> (p, k); }

/** Marks the step the sequencer is playing. */
class StepCursor final : public juce::Component, private juce::Timer
{
public:
    explicit StepCursor (OndesProcessor& p) : proc (p) { startTimerHz (40); }
    void paint (juce::Graphics& g) override
    {
        const float w = (float) getWidth() / 16.0f; const int len = (int) proc.apvts.getRawParameterValue ("sqLen")->load();
        for (int i = 0; i < 16; ++i)
        {
            g.setColour (i == step ? amber : (i < len ? line.brighter (0.25f) : field));
            g.fillRoundedRectangle (w * (float) i + 5, 2, w - 10, 5, 2);
        }
    }
private:
    void timerCallback() override
    {
        const int s = proc.engine.seqStep.load(), l = (int) proc.apvts.getRawParameterValue ("sqLen")->load();
        if (s != step || l != length) { step = s; length = l; repaint(); }
    }
    OndesProcessor& proc; int step = -1, length = 0;
};

/** One lane of the sequencer: sixteen bars, drawn with the mouse in a single stroke. */
class StepLane final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    StepLane (OndesProcessor& p, int firstParam, juce::Colour c) : proc (p), first (firstParam), colour (c)
    {
        setTooltip ("Drag across the steps to draw. Double-click resets a step."); startTimerHz (25);
    }
    void paint (juce::Graphics& g) override
    {
        const float w = (float) getWidth() / 16.0f, h = (float) getHeight() - 4; const int len = (int) proc.apvts.getRawParameterValue ("sqLen")->load();
        for (int i = 0; i < 16; ++i)
        {
            const auto& info = paramInfo (first + i * stride); const float v = shown[(size_t) i], n = (v - info.min) / (info.max - info.min);
            const bool active = i < len && shownOn[(size_t) i] > 0.5f, note = info.min < 0;
            const juce::Rectangle<float> cell (w * (float) i + 3, 2, w - 6, h);
            g.setColour (field); g.fillRoundedRectangle (cell, 4.0f);
            const auto c = colour.withMultipliedAlpha (active ? 1.0f : 0.25f);
            if (note)
            {
                const float y = juce::jmap (n, cell.getBottom() - 5, cell.getY() + 5), mid = cell.getCentreY();
                g.setColour (c.withMultipliedAlpha (0.28f)); g.fillRect (juce::Rectangle<float>::leftTopRightBottom (cell.getX(), juce::jmin (y, mid), cell.getRight(), juce::jmax (y, mid)));
                g.setColour (c); g.fillRoundedRectangle (cell.getX(), y - 2.5f, cell.getWidth(), 5, 2.5f);
                g.setColour (text.withMultipliedAlpha (active ? 0.95f : 0.4f)); g.setFont (medium (13.0f));
                g.drawText ((v > 0 ? "+" : "") + juce::String ((int) v), cell.withHeight (18).withY (y > mid ? cell.getY() + 4 : cell.getBottom() - 20), juce::Justification::centred);
            }
            else { g.setColour (c); g.fillRoundedRectangle (cell.withTop (cell.getBottom() - juce::jmax (3.0f, n * h)), 4.0f); }
        }
    }
    void mouseDown (const juce::MouseEvent& e) override { if (e.mods.isPopupMenu()) { showParameterMenu (proc, first + stepAt (e) * stride, *this); return; } last = -1; draw (e); }
    void mouseDrag (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) draw (e); }
    void mouseUp (const juce::MouseEvent&) override { for (int i = 0; i < 16; ++i) if (touched[(size_t) i]) { proc.param (first + i * stride)->endChangeGesture(); touched[(size_t) i] = false; } }
    void mouseDoubleClick (const juce::MouseEvent& e) override { set (stepAt (e), proc.param (first + stepAt (e) * stride)->getDefaultValue()); }
private:
    static constexpr int stride = P::s2On - P::s1On;
    int stepAt (const juce::MouseEvent& e) const { return juce::jlimit (0, 15, e.x * 16 / juce::jmax (1, getWidth())); }
    void set (int step, float n)
    {
        auto* q = proc.param (first + step * stride);
        if (! touched[(size_t) step]) { q->beginChangeGesture(); touched[(size_t) step] = true; }
        q->setValueNotifyingHost (n);
    }
    void draw (const juce::MouseEvent& e)
    {
        const int now = stepAt (e); const float n = juce::jlimit (0.0f, 1.0f, 1.0f - ((float) e.y - 5) / ((float) getHeight() - 10));
        for (int i = last < 0 ? now : juce::jmin (last, now); i <= juce::jmax (last, now); ++i) set (i, n); // fast strokes leave no gaps
        last = now; timerCallback();
    }
    void timerCallback() override
    {
        std::array<float, 16> a {}, b {}; const int l = (int) proc.apvts.getRawParameterValue ("sqLen")->load();
        for (int i = 0; i < 16; ++i) { a[(size_t) i] = proc.apvts.getRawParameterValue (paramInfo (first + i * stride).id)->load(); b[(size_t) i] = proc.apvts.getRawParameterValue (paramInfo (P::s1On + i * stride).id)->load(); }
        if (a != shown || b != shownOn || l != length) { shown = a; shownOn = b; length = l; repaint(); }
    }
    OndesProcessor& proc; int first; juce::Colour colour; std::array<float, 16> shown {}, shownOn {}; std::array<bool, 16> touched {}; int last = -1, length = 0;
};

/** Table of learned controllers with an individual range and response curve for each. */
class MappingTable final : public juce::Component, private juce::Timer
{
public:
    explicit MappingTable (OndesProcessor& p) : proc (p)
    {
        port.setViewedComponent (&body, false); port.setScrollBarsShown (true, false); addAndMakeVisible (port); rebuild(); startTimerHz (8);
    }
    void resized() override { port.setBounds (getLocalBounds().withTrimmedTop (20)); layout(); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (textDim); g.setFont (regular (14.0f));
        const auto col = [&] (const juce::String& t, float a, float b, juce::Justification j) { g.drawText (t, juce::Rectangle<float> (a * (float) getWidth(), 0, (b - a) * (float) getWidth(), 18), j); };
        col ("Controller", 0.01f, 0.18f, juce::Justification::centredLeft); col ("Parameter", 0.18f, 0.48f, juce::Justification::centredLeft);
        col ("From", 0.48f, 0.62f, juce::Justification::centred); col ("To", 0.62f, 0.76f, juce::Justification::centred); col ("Curve", 0.76f, 0.90f, juce::Justification::centred);
        if (rows.empty()) { g.setFont (regular (14.5f)); g.drawFittedText ("Nothing mapped yet. Right-click any control, choose MIDI Learn and move a controller.", getLocalBounds().withTrimmedTop (20), juce::Justification::centred, 2); }
    }
private:
    struct Row final : juce::Component
    {
        Row (OndesProcessor& p, int cc) : proc (p), num (cc)
        {
            auto& s = p.engine.cc[(size_t) cc];
            const auto set = [this] (juce::Slider& k, double lo, double value, std::atomic<float>& target, const juce::String& tip)
            {
                k.setSliderStyle (juce::Slider::LinearHorizontal); k.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0); k.setRange (lo, 1.0); k.setValue (value, juce::dontSendNotification);
                k.setPopupDisplayEnabled (true, false, nullptr); k.setNumDecimalPlacesToDisplay (2); k.setTooltip (tip);
                k.onValueChange = [&k, &target] { target.store ((float) k.getValue()); }; addAndMakeVisible (k);
            };
            set (from, 0, s.lo.load(), s.lo, "Value when the controller is at 0"); set (to, 0, s.hi.load(), s.hi, "Value when the controller is at 127"); set (bend, -1, s.shape.load(), s.shape, "Response curve");
            clear.setButtonText ("Remove"); clear.onClick = [this] { proc.engine.cc[(size_t) num].param.store (-1); }; addAndMakeVisible (clear);
            name = p.param (s.param.load()) != nullptr ? p.param (s.param.load())->getName (48) : juce::String();
        }
        void paint (juce::Graphics& g) override
        {
            g.setColour (line); g.drawHorizontalLine (getHeight() - 1, 0, (float) getWidth());
            g.setColour (text); g.setFont (medium (14.0f)); g.drawText ("CC " + juce::String (num), 6, 0, 80, getHeight(), juce::Justification::centredLeft);
            g.setFont (regular (14.0f)); g.drawFittedText (name, juce::Rectangle<float> (0.18f * (float) getWidth(), 0, 0.29f * (float) getWidth(), (float) getHeight()).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
        }
        void resized() override
        {
            const auto cell = [this] (float a, float b) { return juce::Rectangle<float> (a * (float) getWidth(), 3, (b - a) * (float) getWidth(), (float) getHeight() - 6).reduced (4, 0).toNearestInt(); };
            from.setBounds (cell (.48f, .62f)); to.setBounds (cell (.62f, .76f)); bend.setBounds (cell (.76f, .90f)); clear.setBounds (cell (.90f, 1.0f));
        }
        OndesProcessor& proc; int num; juce::String name; juce::Slider from, to, bend; juce::TextButton clear;
    };
    void timerCallback() override
    {
        int h = 0; for (auto& s : proc.engine.cc) h = h * 31 + s.param.load() + 1;
        if (h != hash) rebuild();
    }
    void rebuild()
    {
        rows.clear(); hash = 0;
        for (int i = 0; i < 128; ++i) { const int id = proc.engine.cc[(size_t) i].param.load(); hash = hash * 31 + id + 1; if (id >= 0) { rows.push_back (std::make_unique<Row> (proc, i)); body.addAndMakeVisible (*rows.back()); } }
        layout(); repaint();
    }
    void layout()
    {
        const int w = juce::jmax (10, port.getWidth() - 10); body.setSize (w, (int) rows.size() * 28);
        for (size_t i = 0; i < rows.size(); ++i) rows[i]->setBounds (0, (int) i * 28, w, 28);
    }
    OndesProcessor& proc; juce::Viewport port; juce::Component body; std::vector<std::unique_ptr<Row>> rows; int hash = -1;
};

/** The four operating modes as a two by two grid. */
class ModeGrid final : public juce::Component
{
public:
    explicit ModeGrid (OndesProcessor& p) : proc (p), items (p.param (P::opMode)->getAllValueStrings()), attach (*p.param (P::opMode), [this] (float x) { value = juce::roundToInt (x); repaint(); }) { attach.sendInitialUpdate(); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (field); g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
        for (int i = 0; i < 4; ++i)
        {
            const auto r = juce::Rectangle<int> ((i & 1) * getWidth() / 2, (i >> 1) * getHeight() / 2, getWidth() / 2, getHeight() / 2).reduced (2);
            if (i == value) { g.setColour (amber); g.fillRoundedRectangle (r.toFloat(), 5.0f); }
            g.setColour (i == value ? bg : textDim); g.setFont (medium (13.5f)); g.drawText (items[i], r, juce::Justification::centred);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) showParameterMenu (proc, P::opMode, *this);
        else attach.setValueAsCompleteGesture ((float) ((e.x * 2 >= getWidth() ? 1 : 0) + (e.y * 2 >= getHeight() ? 2 : 0)));
    }
private:
    OndesProcessor& proc; juce::StringArray items; int value = 0; juce::ParameterAttachment attach;
};

/** One click to a known-good controller set-up. */
class SetupButtons final : public juce::Component
{
public:
    explicit SetupButtons (OndesProcessor& p) : proc (p)
    {
        osmose.setButtonText ("Expressive E Osmose"); keyboard.setButtonText ("Standard keyboard");
        osmose.onClick = [this] { apply ({ { P::midiMode, 1 }, { P::mpeMembers, 15 }, { P::mpeBend, 48 }, { P::mpeMaster, 2 }, { P::velCurve, 0 }, { P::presCurve, 0.15f }, { P::timbCurve, 0 }, { P::presSmooth, 6 } }); };
        keyboard.onClick = [this] { apply ({ { P::midiMode, 0 }, { P::stdBend, 2 }, { P::velCurve, 0 }, { P::presCurve, 0 }, { P::timbCurve, 0 }, { P::ctlCurve, 0 }, { P::presSmooth, 8 }, { P::ccVib, 1 }, { P::ccExpr, 11 }, { P::ccTimb, 74 }, { P::ccSus, 64 } }); };
        addAndMakeVisible (osmose); addAndMakeVisible (keyboard);
    }
    void resized() override { auto r = getLocalBounds().reduced (4, 0); osmose.setBounds (r.removeFromTop (34)); r.removeFromTop (8); keyboard.setBounds (r.removeFromTop (34)); }
private:
    void apply (std::initializer_list<std::pair<int, float>> v)
    {
        for (auto [id, x] : v) { auto* q = proc.param (id); q->beginChangeGesture(); q->setValueNotifyingHost (q->convertTo0to1 (x)); q->endChangeGesture(); }
    }
    OndesProcessor& proc; juce::TextButton osmose, keyboard;
};
}

std::unique_ptr<juce::Component> createMainPanel (OndesProcessor& p)
{
    auto page = std::make_unique<Page> (p);
    const auto mode = [&p] { return (int) p.apvts.getRawParameterValue ("opMode")->load(); };
    page->section ("A   Pure tone", { 14, 8, 278, 274 }, P::aOn).audibleWhen ([] { return true; })
        .row (30).choice (P::aWave).row (4).gap().row (54).add (view (p, LiveView::waveform), 1).row (6).gap()
        .row (K).knob (P::aFine, "Fine tune").knob (P::aPhase, "Phase")
        .row (K).knob (P::aDetune, "Detune").knob (P::aPW, "Pulse width");
    page->section ("B   Harmonic", { 302, 8, 278, 274 }, P::bOn).accent (coral).audibleWhen ([mode] { return mode() != 0; })
        .row (30).add (std::make_unique<StructureStrip> (p), 1).row (4).gap().row (54).add (view (p, LiveView::partialSpectrum), 1).row (6).gap()
        .row (K).knob (P::bMorph, "Morph").knob (P::bAmount, "Harmonics").knob (P::bBalance, "Balance").knob (P::bShape, "Spectrum")
        .row (K).knob (P::bFmAmt, "FM amount").knob (P::bFmRate, "FM rate").knob (P::bDetune, "Detune").knob (P::bMove, "Movement");
    page->section ("C   Resonance", { 590, 8, 278, 274 }, P::cOn).accent (ice).audibleWhen ([mode] { return mode() >= 2; })
        .row (30).choice (P::cModel).choice (P::resRoute).row (4).gap().row (54).add (view (p, LiveView::modalSpectrum), 1).row (6).gap()
        .row (K).knob (P::cMaterial, "Material").knob (P::cReso, "Resonance").knob (P::cDamp, "Damping").knob (P::cDecay, "Decay")
        .row (K).knob (P::cSize, "Body size").knob (P::cExcite, "Excitation").knob (P::cMix, "Mix").knob (P::busMix, "Bus mix");
    page->section ("Mixer", { 878, 8, 208, 448 })
        .row (22).text ("A", 1, juce::Justification::centred).text ("B", 1, juce::Justification::centred).text ("C", 1, juce::Justification::centred)
        .row (118).fader (P::aLevel, true).fader (P::bLevel, true).tint (coral).fader (P::cLevel, true).tint (ice).row (6).gap()
        .row (68).knob (P::aPan, "Pan").knob (P::bPan, "Pan").tint (coral).knob (P::cPan, "Pan").tint (ice)
        .row (68).knob (P::aOct, "Octave").knob (P::bOct, "Octave").tint (coral).knob (P::cOct, "Octave").tint (ice)
        .row (68).knob (P::aTune, "Tune").knob (P::bTune, "Tune").tint (coral).knob (P::cTune, "Tune").tint (ice)
        .row (6).gap().row (18).text ("A+B").text ("Balance", 1, juce::Justification::centred).text ("C", 1, juce::Justification::centredRight)
        .row (24).fader (P::balance, false);
    page->section ("Mode", { 14, 292, 206, 164 })
        .row (56).add (std::make_unique<ModeGrid> (p), 1).row (8).gap().row (30).choice (P::voiceMode).row (4).gap().row (26).toggle (P::gOn, "Glide");
    page->section ("Expression", { 230, 292, 206, 164 })
        .row (30).choice (P::timbTarget, 1.2f, "Timbre to").row (8).gap().row (84).knob (P::velAmt, "Velocity").knob (P::presAmt, "Pressure").knob (P::timbAmt, "Timbre");
    page->section ("Vibrato", { 446, 292, 206, 164 })
        .row (30).choice (P::vType).row (8).gap().row (84).knob (P::vRate, "Rate").knob (P::vDepth, "Depth").knob (P::vDelay, "Delay");
    page->section ("Tone", { 662, 292, 206, 164 })
        .row (30).choice (P::fType).row (8).gap().row (84).knob (P::fCut, "Cutoff").knob (P::fRes, "Resonance").knob (P::fEnv, "Envelope");
    return page;
}

std::unique_ptr<juce::Component> createSynthesisPanel (OndesProcessor& p)
{
    auto page = std::make_unique<Page> (p);
    auto& h = page->section ("Custom waveform", { 14, 8, 236, 222 });
    h.row (158); for (int i = 0; i < 8; ++i) h.fader (P::aH1 + i, true);
    h.row (22); for (int i = 1; i <= 8; ++i) h.text (juce::String (i), 1, juce::Justification::centred);
    page->section ("Amplitude envelope", { 260, 8, 316, 222 }).row (98).add (view (p, LiveView::ampEnvelope), 1).row (8).gap()
        .row (K).knob (P::aA, "Attack").knob (P::aD, "Decay").knob (P::aS, "Sustain").knob (P::aR, "Release").knob (P::velAtk, "Vel. attack");
    page->section ("Timbre envelope", { 586, 8, 270, 222 }).row (98).add (view (p, LiveView::timbreEnvelope), 1).row (8).gap()
        .row (K).knob (P::tA, "Attack").knob (P::tD, "Decay").knob (P::tS, "Sustain").knob (P::tR, "Release");
    page->section ("Filter", { 866, 8, 220, 222 }).row (30).choice (P::fType).row (6).gap()
        .row (K).knob (P::fCut, "Cutoff").knob (P::fRes, "Resonance").row (K).knob (P::fEnv, "Envelope").knob (P::fKey, "Key track");
    page->section ("Voices", { 14, 240, 290, 216 }).row (30).choice (P::voiceMode).choice (P::stealMode, 1.2f, "Steal").row (6).gap()
        .row (28).toggle (P::legato, "Legato in Mono and Unison").row (12).gap()
        .row (84).knob (P::uniVoices, "Unison").knob (P::uniDetune, "Detune").knob (P::uniSpread, "Spread").knob (P::masterTune, "Tuning");
    page->section ("Glide", { 314, 240, 250, 216 }, P::gOn).row (30).choice (P::gMode).row (6).gap()
        .row (28).toggle (P::gLegato, "Only legato").toggle (P::gPoly, "Polyphonic").row (12).gap()
        .row (84).knob (P::gTime, "Time").knob (P::gCurve, "Curve").add (view (p, LiveView::glide), 1.2f);
    page->section ("Vibrato character", { 574, 240, 300, 216 }).row (30).choice (P::vType).row (6).gap().row (28).toggle (P::vGlobal, "One vibrato for all voices").row (12).gap()
        .row (84).knob (P::vAttack, "Attack").knob (P::vShape, "Shape").knob (P::vRandom, "Random").knob (P::vDrift, "Drift").knob (P::wheelVib, "Wheel");
    page->section ("Bus resonator", { 884, 240, 202, 216 }).accent (ice).row (30).choice (P::resRoute).row (6).gap().row (50).add (view (p, LiveView::modalSpectrum), 1).row (6).gap()
        .row (76).knob (P::busNote, "Note").knob (P::busMix, "Mix");
    return page;
}

std::unique_ptr<juce::Component> createExperimentalPanel (OndesProcessor& p)
{
    auto page = std::make_unique<Page> (p);
    page->section ("Harmonic morph", { 14, 8, 531, 219 }, P::xmOn).accent (coral).row (40).text ("Engine B wanders continuously between its harmonic structures.")
        .row (120).knob (P::xmAmt, "Amount").knob (P::xmTarget, "Structure").knob (P::xmSweep, "Sweep").knob (P::xmRate, "Rate");
    page->section ("Spectral movement", { 555, 8, 531, 219 }, P::xsOn).accent (coral).row (40).text ("A window of emphasis travels up and down the partials of Engine B.")
        .row (120).knob (P::xsAmt, "Amount").knob (P::xsRate, "Rate").knob (P::xsWidth, "Width").knob (P::xsPos, "Centre");
    page->section ("Instability", { 14, 237, 531, 219 }, P::xiOn).row (40).text ("Pitch, partials, filter and material drift like an ageing valve circuit.")
        .row (120).knob (P::xiAmt, "Amount").knob (P::xiRate, "Rate").knob (P::xiHarm, "Harmonics").knob (P::xiJump, "Jumps");
    page->section ("Resonance feedback", { 555, 237, 531, 219 }, P::xfOn).accent (ice).row (40).text ("Engine C hears itself. The loop is bounded, so it sings but cannot run away.")
        .row (120).knob (P::xfAmt, "Amount").knob (P::xfTone, "Tone").knob (P::xfDrive, "Drive").gap();
    return page;
}

std::unique_ptr<juce::Component> createModulationPanel (OndesProcessor& p)
{
    auto page = std::make_unique<Page> (p);
    for (int i = 0; i < 2; ++i)
    {
        const int o = i * (P::l2Shape - P::l1Shape);
        page->section ("LFO " + juce::String (i + 1), { 14, 8 + 229 * i, 330, 219 }).row (30).choice (P::l1Shape + o).choice (P::l1Sync + o, 1, "Sync")
            .row (60).add (view (p, i == 0 ? LiveView::lfo1 : LiveView::lfo2), 1).row (6).gap()
            .row (84).knob (P::l1Rate + o, "Rate").knob (P::l1Fade + o, "Fade in").toggle (P::l1Trig + o, "Key trigger", 1.6f);
    }
    auto& m = page->section ("Modulation matrix", { 354, 8, 732, 448 });
    m.row (24).text ("", 0.25f).text ("Source", 1.5f).text ("Amount", 2, juce::Justification::centred).text ("Destination", 1.7f).text ("Polarity", 1.1f);
    for (int i = 0; i < 8; ++i)
    {
        const int b = P::m1Src + i * (P::m2Src - P::m1Src);
        m.row (14).gap().row (33).text (juce::String (i + 1), 0.25f, juce::Justification::centred).choice (b, 1.5f).fader (b + 2, false, 2.0f).choice (b + 1, 1.7f).choice (b + 3, 1.1f);
    }
    return page;
}

std::unique_ptr<juce::Component> createArpPanel (OndesProcessor& p)
{
    auto page = std::make_unique<Page> (p);
    page->section ("Arpeggiator", { 14, 8, 660, 268 }, P::arOn).row (12).gap().row (32).choice (P::arMode, 1, "Pattern").choice (P::arRate, 1, "Rate").row (14).gap()
        .row (110).knob (P::arOct, "Octaves").knob (P::arGate, "Gate").knob (P::arSwing, "Swing")
        .row (12).gap().row (32).toggle (P::arRetrig, "Retrigger on new notes").toggle (P::arHold, "Hold");
    page->section ("Clock", { 684, 8, 402, 268 }).row (12).gap().row (32).toggle (P::arSync, "Follow the host tempo and position").row (14).gap()
        .row (110).knob (P::tempo, "Internal tempo").row (12).gap()
        .row (40).text ("The internal tempo runs when sync is off, and in the standalone application.");
    page->section ("Pattern for a held C major triad", { 14, 286, 1072, 170 }).row (130).add (view (p, LiveView::arpPattern), 1);
    return page;
}

std::unique_ptr<juce::Component> createSequencerPanel (OndesProcessor& p)
{
    auto page = std::make_unique<Page> (p);
    page->section ("Sequencer", { 14, 8, 1072, 140 }, P::sqOn).row (30).choice (P::sqPlay, 1, "Trigger").choice (P::sqClock, 1, "Clock").choice (P::sqRate, 1, "Rate").choice (P::sqDir, 1, "Direction")
        .row (K).knob (P::sqLen, "Length").knob (P::sqSwing, "Swing").knob (P::sqRand, "Randomize").knob (P::sqRoot, "Free run root").knob (P::tempo, "Internal tempo");
    auto& s = page->section ("Steps", { 14, 158, 1072, 298 });
    constexpr float side = 1.35f;
    constexpr int stride = P::s2On - P::s1On;
    s.row (12).text ("", side).add (std::make_unique<StepCursor> (p), 16);
    s.row (24).text ("On", side); for (int i = 0; i < 16; ++i) s.toggle (P::s1On + i * stride, juce::String (i + 1));
    const std::tuple<const char*, int, juce::Colour> lanes[] = { { "Note", 98, amber }, { "Gate", 42, ice }, { "Velocity", 42, coral }, { "Modulation", 42, textDim } };
    for (int l = 0; l < 4; ++l) s.row (std::get<1> (lanes[l])).text (std::get<0> (lanes[l]), side).add (std::make_unique<StepLane> (p, P::s1Note + l, std::get<2> (lanes[l])), 16);
    s.audibleWhen ([&p] { return p.apvts.getRawParameterValue ("sqOn")->load() > 0.5f; });
    return page;
}

std::unique_ptr<juce::Component> createEffectsPanel (OndesProcessor& p)
{
    auto page = std::make_unique<Page> (p);
    page->section ({}, { 14, 8, 1072, 40 }).row (28).toggle (P::fxOn, "Effects active", 1).text ("Signal path: Saturation, Chorus, Delay, Reverb, Stereo", 4, juce::Justification::centredRight);
    page->section ("Saturation", { 14, 58, 260, 190 }, P::satOn).row (30).gap().row (110).knob (P::satDrive, "Drive").knob (P::satMix, "Mix");
    page->section ("Chorus", { 284, 58, 390, 190 }, P::choOn).row (30).gap().row (110).knob (P::choRate, "Rate").knob (P::choDepth, "Depth").knob (P::choMix, "Mix");
    page->section ("Stereo", { 684, 58, 402, 190 }, P::widOn).row (30).gap().row (110).knob (P::widAmt, "Width").knob (P::widPos, "Position");
    page->section ("Delay", { 14, 258, 470, 198 }, P::dlyOn).row (32).toggle (P::dlyPing, "Ping-pong").toggle (P::dlySync, "Sync").choice (P::dlyDiv)
        .row (4).gap().row (110).knob (P::dlyTime, "Time").knob (P::dlyFb, "Feedback").knob (P::dlyMix, "Mix");
    page->section ("Reverb", { 494, 258, 592, 198 }, P::revOn).row (32).choice (P::revMode).gap().toggle (P::revFreeze, "Freeze")
        .row (4).gap().row (110).knob (P::revSize, "Size").knob (P::revDecay, "Decay").knob (P::revDamp, "Damping").knob (P::revWidth, "Width").knob (P::revMix, "Mix");
    return page;
}

std::unique_ptr<juce::Component> createMidiPanel (OndesProcessor& p)
{
    auto page = std::make_unique<Page> (p);
    page->section ("MIDI mode", { 14, 8, 250, 222 }).row (34).add (std::make_unique<Selector> (p, P::midiMode, false), 1).row (16).gap()
        .row (100).knob (P::mpeMembers, "Members").knob (P::mpeBend, "Note bend").knob (P::mpeMaster, "Global bend");
    page->section ("Standard MIDI", { 274, 8, 250, 222 }).row (30).choice (P::atTarget, 1.4f, "Aftertouch")
        .row (K).knob (P::stdBend, "Bend range").knob (P::ccVib, "Vibrato CC").knob (P::ccExpr, "Expr. CC").row (K).knob (P::ccTimb, "Timbre CC").knob (P::ccSus, "Sustain CC").gap();
    page->section ("Response curves", { 534, 8, 250, 222 }).row (30).text ("Left: firm, later.  Right: light, earlier.", 1, juce::Justification::centred)
        .row (K).knob (P::velCurve, "Velocity").knob (P::presCurve, "Pressure").knob (P::timbCurve, "Timbre").row (K).knob (P::ctlCurve, "Wheel, pedal").knob (P::presSmooth, "Smoothing").gap();
    page->section ("Controller setup", { 794, 8, 292, 222 }).row (24).text ("One click for a playable starting point:").row (84).add (std::make_unique<SetupButtons> (p), 1)
        .row (68).text ("These settings belong to your controller. They stay as they are when you change presets.");
    page->section ("Ribbon", { 14, 240, 510, 216 }).row (30).choice (P::rbUse).choice (P::rbQuant).choice (P::rbScale, 1.2f).choice (P::rbRoot, 0.7f).row (8).gap()
        .row (84).knob (P::rbRange, "Range").knob (P::rbGlide, "Glide").knob (P::rbReturn, "Return").knob (P::rbBase, "Centre note").knob (P::rbVibDepth, "Vib. depth").knob (P::rbVibRate, "Vib. rate").knob (P::rbVibShape, "Vib. shape")
        .row (8).gap().row (28).toggle (P::rbHold, "Hold", 0.6f).toggle (P::rbFromPB, "Pitch Bend moves ribbon", 1.4f).toggle (P::rbFromMW, "Mod Wheel adds vibrato", 1.4f);
    page->section ("MIDI Learn", { 534, 240, 552, 216 }).row (180).add (std::make_unique<MappingTable> (p), 1);
    return page;
}

// ------------------------------------------------------------------------------------------- Preset browser
PresetBrowser::PresetBrowser (OndesProcessor& p) : proc (p)
{
    auto names = PresetManager::categories();
    names.insert (0, "User Presets"); names.insert (0, "Favourites"); names.insert (0, "All Presets");
    for (int i = 0; i < names.size(); ++i)
    {
        auto b = std::make_unique<juce::TextButton> (names[i]);
        b->onClick = [this, i] { selectFilter (i); }; addAndMakeVisible (*b); filters.push_back (std::move (b));
    }
    list.setModel (this); list.setRowHeight (27); addAndMakeVisible (list);
    search.setTextToShowWhenEmpty ("Search", textDim); search.setFont (regular (14.5f)); search.setIndents (9, 7); search.onTextChange = [this] { refresh(); }; addAndMakeVisible (search);
    nameField.setFont (regular (14.5f)); nameField.onReturnKey = [this] { confirm(); }; nameField.onEscapeKey = [this] { ask (Ask::none); }; addChildComponent (nameField);
    category.addItemList (PresetManager::categories(), 1); addChildComponent (category);
    save.onClick = [this] { ask (Ask::none); const auto e = proc.presets.save(); message.setText (e.isEmpty() ? "Saved." : e, juce::dontSendNotification); };
    saveAs.onClick = [this] { ask (Ask::saveAs); }; rename.onClick = [this] { ask (Ask::rename); }; remove.onClick = [this] { ask (Ask::remove); };
    ok.onClick = [this] { confirm(); }; cancel.onClick = [this] { ask (Ask::none); }; close.onClick = [this] { if (onClose) onClose(); };
    for (auto* b : { &save, &saveAs, &rename, &remove, &close }) addAndMakeVisible (*b);
    addChildComponent (ok); addChildComponent (cancel);
    message.setFont (regular (13.5f)); message.setColour (juce::Label::textColourId, text); message.setJustificationType (juce::Justification::topLeft); addAndMakeVisible (message);
    proc.presets.addChangeListener (this);
    selectFilter (0);
}
PresetBrowser::~PresetBrowser() { proc.presets.removeChangeListener (this); }

void PresetBrowser::selectFilter (int f)
{
    filter = f;
    for (size_t i = 0; i < filters.size(); ++i) filters[i]->setToggleState ((int) i == f, juce::dontSendNotification);
    refresh();
}
void PresetBrowser::refresh()
{
    shown.clear();
    const auto cats = PresetManager::categories(); const auto text = search.getText().trim();
    const auto& all = proc.presets.all();
    for (int i = 0; i < (int) all.size(); ++i)
    {
        const auto& e = all[(size_t) i];
        const bool ok1 = filter == 0 || (filter == 1 && proc.presets.isFavourite (i)) || (filter == 2 && ! e.isFactory()) || (filter >= 3 && e.category == cats[filter - 3]);
        if (ok1 && (text.isEmpty() || e.name.containsIgnoreCase (text))) shown.push_back (i);
    }
    list.updateContent();
    const auto it = std::find (shown.begin(), shown.end(), proc.presets.currentIndex());
    if (it != shown.end()) { const int row = (int) std::distance (shown.begin(), it); list.selectRow (row, true); list.scrollToEnsureRowIsOnscreen (row); } else list.deselectAllRows();
    const int cur = proc.presets.currentIndex(); const bool user = cur >= 0 && ! all[(size_t) cur].isFactory();
    save.setEnabled (user); rename.setEnabled (user); remove.setEnabled (user);
    for (auto* b : { &save, &rename, &remove }) b->setAlpha (user ? 1.0f : 0.45f);
    list.repaint();
}
void PresetBrowser::visibilityChanged() { if (isVisible()) { ask (Ask::none); refresh(); } }

void PresetBrowser::ask (Ask a)
{
    asking = a; subject = proc.presets.currentIndex();
    const bool edit = a == Ask::saveAs || a == Ask::rename;
    nameField.setVisible (edit); category.setVisible (a == Ask::saveAs); ok.setVisible (a != Ask::none); cancel.setVisible (a != Ask::none);
    const auto name = proc.presets.currentName();
    message.setText (a == Ask::saveAs ? "Name and category for the new preset:" : a == Ask::rename ? "New name:" : a == Ask::remove ? "Delete \"" + name + "\"? This cannot be undone." : juce::String(), juce::dontSendNotification);
    if (a == Ask::saveAs) { const auto c = subject >= 0 ? PresetManager::categories().indexOf (proc.presets.all()[(size_t) subject].category) : 0; category.setSelectedItemIndex (juce::jmax (0, c), juce::dontSendNotification); }
    if (edit) { nameField.setText (a == Ask::rename ? name : name + " 2", false); nameField.selectAll(); if (isShowing()) nameField.grabKeyboardFocus(); }
}
void PresetBrowser::confirm()
{
    const auto a = asking;
    const auto e = a == Ask::saveAs ? proc.presets.saveAs (nameField.getText(), category.getText()) : a == Ask::rename ? proc.presets.rename (subject, nameField.getText()) : proc.presets.remove (subject);
    if (e.isEmpty()) ask (Ask::none);
    message.setText (e.isNotEmpty() ? e : (a == Ask::remove ? "Deleted." : "Saved."), juce::dontSendNotification);
}
void PresetBrowser::paint (juce::Graphics& g)
{
    g.setColour (surface); g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
}
void PresetBrowser::resized()
{
    auto r = getLocalBounds().reduced (16, 14);
    auto left = r.removeFromLeft (190); r.removeFromLeft (16);
    for (size_t i = 0; i < filters.size(); ++i) { filters[i]->setBounds (left.removeFromTop (32)); left.removeFromTop (i == 2 ? 16 : 6); }
    auto right = r.removeFromRight (240); r.removeFromRight (16);
    search.setBounds (r.removeFromTop (30)); r.removeFromTop (8); list.setBounds (r);
    for (auto* b : { &save, &saveAs, &rename, &remove }) { b->setBounds (right.removeFromTop (34)); right.removeFromTop (8); }
    close.setBounds (right.removeFromBottom (34));
    right.removeFromTop (8); message.setBounds (right.removeFromTop (46)); nameField.setBounds (right.removeFromTop (30)); right.removeFromTop (6); category.setBounds (right.removeFromTop (30)); right.removeFromTop (10);
    auto b = right.removeFromTop (32); ok.setBounds (b.removeFromLeft (114)); b.removeFromLeft (12); cancel.setBounds (b);
}
void PresetBrowser::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (! juce::isPositiveAndBelow (row, (int) shown.size())) return;
    const int i = shown[(size_t) row]; const auto& e = proc.presets.all()[(size_t) i];
    if (selected) { g.setColour (raised); g.fillRect (0, 0, w, h); g.setColour (amber); g.fillRect (0, 0, 3, h); }
    
    lamp (g, juce::Rectangle<float> (9, 9).withCentre ({ 18.0f, (float) h * 0.5f }), proc.presets.isFavourite (i) ? 1.0f : 0.0f, amber);
    g.setColour (text); g.setFont (selected ? medium (15.0f) : regular (15.0f)); g.drawText (e.name, 34, 0, w - 230, h, juce::Justification::centredLeft);
    g.setColour (textDim); g.setFont (regular (14.0f)); g.drawText (e.category + (e.isFactory() ? "" : ", user"), w - 200, 0, 184, h, juce::Justification::centredRight);
}
void PresetBrowser::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (! juce::isPositiveAndBelow (row, (int) shown.size())) return;
    if (e.x < 30) proc.presets.toggleFavourite (shown[(size_t) row]); else proc.presets.load (shown[(size_t) row]);
}
