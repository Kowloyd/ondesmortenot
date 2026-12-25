#include "PluginEditor.h"

using namespace ondes;
using namespace look;

namespace { const juce::Rectangle<int> lampArea { 648, 14, 132, 14 }, meterArea { 648, 36, 132, 10 }; }

OndesEditor::OndesEditor (OndesProcessor& p)
    : AudioProcessorEditor (p), proc (p), browser (p), midiMode (p, P::midiMode, false), master (p, P::masterVol, "Volume"),
      ribbonHold (p, P::rbHold, "Hold"), ribbonUse (p, P::rbUse), ribbonQuant (p, P::rbQuant), ribbonRange (p, P::rbRange, "Range"), ribbonGlide (p, P::rbGlide, "Glide"), ribbon (p), keyboard (p)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (canvas);
    canvas.setBounds (0, 0, baseWidth, baseHeight);

    pages = { createMainPanel (p), createSynthesisPanel (p), createExperimentalPanel (p), createModulationPanel (p), createArpPanel (p), createSequencerPanel (p), createEffectsPanel (p), createMidiPanel (p) };
    const float savedScale = proc.uiScale; // setting the limits below resizes the window once
    const char* names[] = { "Main", "Synthesis", "Experimental", "Modulation", "Arpeggiator", "Sequencer", "Effects", "Controllers" };
    for (int i = 0; i < numTabs; ++i)
    {
        const auto n = (size_t) i;
        tabs[n] = std::make_unique<juce::TextButton> (names[i]);
        tabs[n]->onClick = [this, i] { showTab (i); };
        tabs[n]->setComponentID ("tab"); tabs[n]->setColour (juce::TextButton::textColourOnId, text); tabs[n]->setColour (juce::TextButton::textColourOffId, textDim);
        tabs[n]->setBounds (10 + i * 135, 62, 128, 32); canvas.addAndMakeVisible (*tabs[n]);
        pages[n]->setBounds (0, 100, baseWidth, 464); canvas.addChildComponent (*pages[n]);
    }
    presetName.setTooltip ("Open the preset browser"); presetName.onClick = [this] { showBrowser (! browser.isVisible()); }; presetName.setBounds (262, 13, 316, 36);
    previous.setTooltip ("Previous preset"); previous.onClick = [this] { proc.presets.step (-1, &browser.order()); }; previous.setBounds (226, 13, 32, 36);
    next.setTooltip ("Next preset"); next.onClick = [this] { proc.presets.step (1, &browser.order()); }; next.setBounds (582, 13, 32, 36);
    midiMode.setBounds (798, 16, 170, 30);
    master.setBounds (1036, 1, 56, 60);
    panic.setTooltip ("Stop every note and tail"); panic.onClick = [this] { proc.engine.panic(); }; panic.setBounds (978, 33, 54, 21);
    size.setTooltip ("Interface size"); size.setBounds (978, 9, 54, 21);
    size.onClick = [this]
    {
        juce::PopupMenu m;
        for (int s : { 75, 90, 100, 110, 125, 150 }) m.addItem (juce::String (s) + " %", true, juce::roundToInt (proc.uiScale * 100) == s, [this, s] { setScale ((float) s / 100.0f); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (size));
    };
    for (auto* c : std::initializer_list<juce::Component*> { &presetName, &previous, &next, &midiMode, &master, &panic, &size, &ribbonHold, &ribbonUse, &ribbonQuant, &ribbonRange, &ribbonGlide, &ribbon, &keyboard }) canvas.addAndMakeVisible (*c);
    ribbonUse.setBounds (14, 574, 98, 28); ribbonQuant.setBounds (14, 607, 98, 28); ribbonHold.setBounds (15, 640, 92, 24);
    ribbonRange.setBounds (118, 582, 56, 74); ribbonGlide.setBounds (176, 582, 56, 74);
    ribbon.setBounds (236, 570, 854, 98);
    keyboard.setBounds (14, 680, 1072, 70);
    browser.setBounds (14, 104, 1072, 456); browser.onClose = [this] { showBrowser (false); }; canvas.addChildComponent (browser);

    proc.presets.addChangeListener (this);
    updatePresetName();
    showTab (0);
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio ((double) baseWidth / baseHeight);
    setResizeLimits (baseWidth * 3 / 4, baseHeight * 3 / 4, baseWidth * 3 / 2, baseHeight * 3 / 2);
    setScale (savedScale);
    startTimerHz (30);
}

OndesEditor::~OndesEditor() { proc.engine.learnParam = -1; proc.presets.removeChangeListener (this); setLookAndFeel (nullptr); }

void OndesEditor::setScale (float s) { setSize (juce::roundToInt (baseWidth * s), juce::roundToInt (baseHeight * s)); }

void OndesEditor::resized()
{
    const float s = (float) getWidth() / (float) baseWidth;
    proc.uiScale = juce::jlimit (0.75f, 1.5f, s);
    canvas.setTransform (juce::AffineTransform::scale (s));
    size.setButtonText (juce::String (juce::roundToInt (s * 100)) + " %");
}

void OndesEditor::showTab (int t)
{
    tab = juce::jlimit (0, numTabs - 1, t);
    browser.setVisible (false);
    for (int i = 0; i < numTabs; ++i) { pages[(size_t) i]->setVisible (i == tab); tabs[(size_t) i]->setToggleState (i == tab, juce::dontSendNotification); }
}
void OndesEditor::showBrowser (bool on) { browser.setVisible (on); pages[(size_t) tab]->setVisible (! on); if (on) browser.toFront (false); }

void OndesEditor::updatePresetName()
{
    const auto t = proc.presets.currentName() + (proc.presets.isModified() ? "  (edited)" : "");
    if (t != presetName.getButtonText()) presetName.setButtonText (t);
}

void OndesEditor::timerCallback()
{
    for (int i = 0; i < 8; ++i)
    {
        const float l = proc.engine.voiceLevel[(size_t) i].load(), b = l > 1.0e-4f ? juce::jlimit (0.25f, 1.0f, 0.3f + 2.2f * std::sqrt (l)) : 0.0f;
        if (std::abs (b - lamps[i]) > 0.02f || (b <= 0 && lamps[i] > 0)) { lamps[i] = b; canvas.repaint (lampArea.expanded (8)); }
    }
    const float m[2] = { proc.engine.meterL.load(), proc.engine.meterR.load() };
    for (int i = 0; i < 2; ++i) if (std::abs (m[i] - meter[i]) > 0.002f) { meter[i] = m[i]; canvas.repaint (meterArea.expanded (2)); }

    const int learning = proc.engine.learnParam.load();
    juce::String text = notice;
    if (learning >= 0) { text = "MIDI Learn: move a controller for " + proc.param (learning)->getName (48); noticeTicks = 0; }
    else if (wasLearning && proc.engine.lastBoundCc.load() >= 0) { text = "Mapped to CC " + juce::String (proc.engine.lastBoundCc.load()); noticeTicks = 75; }
    else if (noticeTicks == 0 || --noticeTicks == 0) text = {};
    wasLearning = learning >= 0;
    if (text != notice) { notice = text; canvas.repaint (0, 0, 226, 60); }
    updatePresetName();
}

void OndesEditor::paint (juce::Graphics& g) { g.fillAll (bg); }

void OndesEditor::paintCanvas (juce::Graphics& g)
{
    g.fillAll (bg);
    g.setColour (bar); g.fillRect (0, 0, baseWidth, 98); g.fillRect (0, 564, baseWidth, 108);
    g.setColour (line.withAlpha (0.6f)); g.fillRect (0, 97, baseWidth, 1); g.fillRect (0, 564, baseWidth, 1);
    g.setColour (text); g.setFont (display (32.0f).withExtraKerningFactor (0.14f)); g.drawText ("ONDES", 16, 6, 200, 34, juce::Justification::centredLeft);
    g.setFont (regular (12.0f)); g.setColour (notice.isEmpty() ? textDim : amber);
    g.drawFittedText (notice.isEmpty() ? juce::String ("Expressive instrument") : notice, 17, 38, 200, 18, juce::Justification::centredLeft, 1, 0.6f);
    for (int i = 0; i < 8; ++i) lamp (g, juce::Rectangle<float> (8, 8).withCentre ({ (float) lampArea.getX() + 5.0f + (float) i * 17.4f, (float) lampArea.getCentreY() }), lamps[i], amber);
    for (int i = 0; i < 2; ++i)
    {
        const auto r = meterArea.withHeight (4).translated (0, i * 6).toFloat();
        g.setColour (line); g.fillRoundedRectangle (r, 2.0f);
        const float db = juce::Decibels::gainToDecibels (meter[i], -60.0f), w = r.getWidth() * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        g.setColour (db > -1.0f ? coral : amber); if (w > 1) g.fillRoundedRectangle (r.withWidth (w), 2.0f);
    }
}
