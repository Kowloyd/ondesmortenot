// Tests of the JUCE layer: parameters, state, presets, editor, and the built VST3 loaded through a real host.
#include "PluginEditor.h"

using namespace ondes;
static int failures = 0, checks = 0;
#define CHECK(cond, ...) do { ++checks; if (! (cond)) { ++failures; std::printf ("    FAIL line %d  %s  ", __LINE__, #cond); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (false)

static float value (OndesProcessor& p, int id) { return p.apvts.getRawParameterValue (paramInfo (id).id)->load(); }
static float play (juce::AudioProcessor& p, juce::MidiBuffer midi, int blocks = 40, int n = 512)
{
    juce::AudioBuffer<float> b (p.getTotalNumOutputChannels(), n); float peak = 0;
    for (int i = 0; i < blocks; ++i) { b.clear(); p.processBlock (b, midi); midi.clear(); peak = juce::jmax (peak, b.getMagnitude (0, n)); }
    return peak;
}

static void testParameters()
{
    OndesProcessor p (juce::File::createTempFile ("ondes"));
    p.prepareToPlay (48000, 512);
    CHECK (p.getParameters().size() == P::count, "%d parameters", p.getParameters().size());
    for (auto* q : p.getParameters()) CHECK (q->isAutomatable(), "%s is automatable", q->getName (40).toRawUTF8());
    for (int i = 0; i < P::count; ++i) // text <-> value for every parameter, and the engine's own CC mapping must agree with JUCE's
    {
        auto* q = p.param (i);
        for (float x : { 0.0f, 0.2f, 0.5f, 0.9f, 1.0f })
        {
            q->setValueNotifyingHost (x); const float real = value (p, i);
            CHECK (std::abs (q->getValueForText (q->getCurrentValueAsText()) - q->convertTo0to1 (real)) < 0.06f, "%s text round trip \"%s\"", paramInfo (i).id, q->getCurrentValueAsText().toRawUTF8());
            p.engine.cc[7].lo = x; p.engine.cc[7].hi = x; p.engine.cc[7].param = i;
            const MidiEvent e { 0, 0xB0, 7, 64 }; float l[16], r[16]; p.engine.process (l, r, 16, &e, 1, {});
            CHECK (std::abs (p.engine.param (i) - real) <= 2.0e-3f * (paramInfo (i).max - paramInfo (i).min), "%s CC mapping %.4f vs %.4f", paramInfo (i).id, p.engine.param (i), real);
        }
    }
}

static void testState()
{
    const auto dir = juce::File::createTempFile ("ondes");
    OndesProcessor a (dir), b (dir); juce::Random rng (5);
    for (int i = 0; i < P::count; ++i) if (i != P::rbTouch && i != P::rbPos) a.param (i)->setValueNotifyingHost (rng.nextFloat());
    a.engine.cc[33].lo = .25f; a.engine.cc[33].hi = .75f; a.engine.cc[33].shape = -.5f; a.engine.cc[33].param = P::xfAmt; a.uiScale = 1.25f;
    juce::MemoryBlock m; a.getStateInformation (m); b.setStateInformation (m.getData(), (int) m.getSize());
    for (int i = 0; i < P::count; ++i) if (i != P::rbTouch && i != P::rbPos) CHECK (std::abs (value (a, i) - value (b, i)) <= 1.0e-5f * (paramInfo (i).max - paramInfo (i).min), "%s %.5f %.5f", paramInfo (i).id, value (a, i), value (b, i));
    CHECK (b.engine.cc[33].param == P::xfAmt && b.engine.cc[33].lo == .25f && b.engine.cc[33].hi == .75f && b.engine.cc[33].shape == -.5f, "MIDI map restored");
    CHECK (std::abs (b.uiScale - 1.25f) < 1e-6f && b.presets.currentName() == a.presets.currentName() && b.presets.isModified(), "session details");
    b.setStateInformation ("garbage", 7); CHECK (std::abs (value (b, P::aLevel) - value (a, P::aLevel)) < 1e-5f, "damaged state is ignored");
}

static void testPresets()
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("ondes_test_presets/Presets"); dir.getParentDirectory().deleteRecursively();
    OndesProcessor p (dir); auto& m = p.presets;
    CHECK ((int) m.all().size() == 200, "%d factory presets", (int) m.all().size());
    p.param (P::midiMode)->setValueNotifyingHost (1.0f);
    for (int i = 0; i < 200; ++i)
    {
        m.load (i); float v[P::count]; loadFactoryPreset (i, v);
        for (int k = 0; k < P::count; ++k) if (isPresetParam (k)) CHECK (std::abs (value (p, k) - v[k]) <= 2.0e-4f * (paramInfo (k).max - paramInfo (k).min), "%s %s %.4f %.4f", m.currentName().toRawUTF8(), paramInfo (k).id, value (p, k), v[k]);
        CHECK (! m.isModified(), "fresh preset is unmodified");
    }
    CHECK (value (p, P::midiMode) == 1.0f, "controller set-up survives preset changes");
    CHECK (m.save().isNotEmpty(), "factory presets are write-protected");
    m.load (125); p.param (P::fCut)->setValueNotifyingHost (0.33f); p.param (P::m4Src)->setValueNotifyingHost (0.5f); CHECK (m.isModified(), "edit detected");
    const float cut = value (p, P::fCut), src = value (p, P::m4Src);
    CHECK (m.saveAs ("My Wave", "Resonant").isEmpty() && m.currentName() == "My Wave" && ! m.isModified(), "save as");
    CHECK (m.saveAs ("my wave", "Resonant").isNotEmpty() && m.saveAs ("  ", "Resonant").isNotEmpty() && m.saveAs ("Oraison", "Resonant").isNotEmpty(), "name clashes refused");
    m.load (3); int mine = -1; for (int i = 0; i < (int) m.all().size(); ++i) if (m.all()[(size_t) i].name == "My Wave") mine = i; m.load (mine);
    CHECK (std::abs (value (p, P::fCut) - cut) < 0.5f && value (p, P::m4Src) == src, "user preset recalls sound and modulation");
    p.param (P::aLevel)->setValueNotifyingHost (0.1f); CHECK (m.save().isEmpty() && ! m.isModified(), "save overwrites user preset");
    m.toggleFavourite (mine); m.toggleFavourite (7); CHECK (m.rename (mine, "Renamed Wave").isEmpty() && m.currentName() == "Renamed Wave" && m.isFavourite (m.currentIndex()), "rename keeps favourite");
    { OndesProcessor q (dir); CHECK (q.presets.all().size() == 201 && q.presets.isFavourite (7), "library is persistent"); }
    CHECK (m.remove (m.currentIndex()).isEmpty() && m.all().size() == 200 && m.remove (0).isNotEmpty(), "delete");
    m.load (199); m.step (1); CHECK (m.currentIndex() == 0, "next wraps"); m.step (-1); CHECK (m.currentIndex() == 199, "previous wraps");
    dir.getParentDirectory().deleteRecursively();
}

static void testProcessor()
{
    OndesProcessor p (juce::File::createTempFile ("ondes"));
    for (double sr : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
    {
        p.setRateAndBufferSizeDetails (sr, 512); p.prepareToPlay (sr, 512);
        CHECK (play (p, juce::MidiBuffer (juce::MidiMessage::noteOn (1, 60, 0.8f))) > 0.01f, "sound at %.0f", sr); play (p, juce::MidiBuffer (juce::MidiMessage::allNotesOff (1)));
    }
    juce::AudioProcessor::BusesLayout mono, stereo, quad; mono.outputBuses.add (juce::AudioChannelSet::mono()); stereo.outputBuses.add (juce::AudioChannelSet::stereo()); quad.outputBuses.add (juce::AudioChannelSet::quadraphonic());
    CHECK (p.checkBusesLayoutSupported (mono) && p.checkBusesLayoutSupported (stereo) && ! p.checkBusesLayoutSupported (quad), "bus layouts");
    CHECK (p.setBusesLayout (mono), "switch to mono"); p.prepareToPlay (48000, 512); CHECK (play (p, juce::MidiBuffer (juce::MidiMessage::noteOn (1, 60, 0.8f))) > 0.01f, "mono sound");

    // Interoperability: zone messages written by JUCE's own MPE implementation must configure our engine.
    OndesProcessor q (juce::File::createTempFile ("ondes")); q.prepareToPlay (48000, 512); q.param (P::midiMode)->setValueNotifyingHost (1.0f); play (q, {}, 1);
    auto zone = juce::MPEMessages::setLowerZone (4, 24, 2); play (q, zone, 1);
    juce::MidiBuffer notes; notes.addEvent (juce::MidiMessage::pitchWheel (3, 8192 + 4096), 0); notes.addEvent (juce::MidiMessage::noteOn (3, 60, 0.8f), 1); notes.addEvent (juce::MidiMessage::noteOn (9, 60, 0.8f), 2); play (q, notes, 10);
    int n = 0; double pitch = 0; for (auto& v : q.engine.getSynth().voices) if (v.active()) { ++n; pitch = v.pitch(); }
    CHECK (n == 1 && std::abs (pitch - 72) < 0.6, "JUCE MPE zone: %d voices, pitch %.2f", n, pitch);

    q.beginLearn (P::revMix); juce::MidiBuffer cc (juce::MidiMessage::controllerEvent (1, 30, 127)); play (q, cc, 1); q.flushToMessageThread();
    CHECK (std::abs (value (q, P::revMix) - 1) < 1e-5f && q.ccFor (P::revMix) == 30, "MIDI Learn reaches the host parameter"); q.clearMapping (P::revMix); CHECK (q.ccFor (P::revMix) == -1, "mapping cleared");
    q.guiNote (64, true, 0.7f); play (q, {}, 5); bool heard = false; for (auto& v : q.engine.getSynth().voices) heard |= v.active() && v.note == 64; CHECK (heard, "on-screen keyboard");
}

static void countControls (juce::Component& c, int& sliders, int& others) { for (auto* k : c.getChildren()) { if (dynamic_cast<juce::Slider*> (k)) ++sliders; else if (dynamic_cast<juce::Button*> (k) || dynamic_cast<juce::ComboBox*> (k)) ++others; countControls (*k, sliders, others); } }

static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

static void testEditor (const juce::File& shots)
{
    OndesProcessor p (juce::File::createTempFile ("ondes")); p.prepareToPlay (48000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor()); auto* ed = dynamic_cast<OndesEditor*> (e.get());
    CHECK (ed != nullptr && ed->getWidth() == 1100 && ed->getHeight() == 760, "%d x %d", e->getWidth(), e->getHeight());
    int s = 0, o = 0; countControls (*ed, s, o); std::printf ("    %d sliders and knobs, %d switches, menus and buttons\n", s, o); CHECK (s > 140 && o > 80, "controls present");
    p.presets.load (125); play (p, juce::MidiBuffer (juce::MidiMessage::noteOn (1, 48, 0.9f)), 30); p.param (P::rbPos)->setValueNotifyingHost (0.68f); play (p, {}, 60);
    for (int t = 0; t <= OndesEditor::numTabs; ++t)
    {
        if (t < OndesEditor::numTabs) { p.presets.load (t == 5 ? 184 : t == 4 ? 36 : t == 3 ? 137 : t == 6 ? 48 : t == 2 ? 129 : 125); ed->showTab (t); } else ed->showBrowser (true);
        if (shots == juce::File()) continue;
        pump (250);
        juce::PNGImageFormat png; const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.5f);
        const auto f = shots.getChildFile ("tab" + juce::String (t) + ".png"); f.deleteFile(); juce::FileOutputStream out (f); png.writeImageToStream (img, out);
    }
    ed->setSize (825, 570); CHECK (std::abs (p.uiScale - 0.75f) < 0.01f, "75 %%"); ed->setSize (1650, 1140); CHECK (std::abs (p.uiScale - 1.5f) < 0.01f, "150 %%");
    if (shots != juce::File()) { ed->setSize (825, 570); ed->showTab (0); juce::PNGImageFormat png; const auto f = shots.getChildFile ("small.png"); f.deleteFile(); juce::FileOutputStream out (f); png.writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f), out); }
}

static void testHostedVst3 (const juce::File& shots)
{
    juce::VST3PluginFormat format; juce::OwnedArray<juce::PluginDescription> found; const juce::File built (ONDES_VST3_PATH);
    juce::File bundle = built; while (bundle.getFileExtension() != ".vst3" || (bundle.getParentDirectory().getFullPathName().contains (".vst3"))) { const auto up = bundle.getParentDirectory(); if (up == bundle) break; bundle = up; }
    format.findAllTypesForFile (found, bundle.getFullPathName()); CHECK (found.size() == 1, "VST3 found at %s", bundle.getFullPathName().toRawUTF8()); if (found.isEmpty()) return;
    CHECK (found[0]->name == "ONDES" && found[0]->isInstrument, "description");
    juce::String error; auto plug = std::unique_ptr<juce::AudioPluginInstance> (format.createInstanceFromDescription (*found[0], 48000, 512, error)); CHECK (plug != nullptr, "%s", error.toRawUTF8()); if (plug == nullptr) return;
    plug->prepareToPlay (48000, 512); CHECK (play (*plug, juce::MidiBuffer (juce::MidiMessage::noteOn (1, 60, 0.9f))) > 0.01f, "hosted VST3 makes sound");
    CHECK (plug->getParameters().size() >= P::count, "hosted parameters %d", plug->getParameters().size());
    for (auto* q : plug->getParameters()) if (q->getName (40) == "Reverb Mix") q->setValue (0.77f);
    play (*plug, {}, 2); pump (60); juce::MemoryBlock state; plug->getStateInformation (state); CHECK (state.getSize() > 1000, "hosted state");
    if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() != nullptr) // needs a screen (or xvfb-run)
    {
        std::unique_ptr<juce::AudioProcessorEditor> e (plug->createEditorAndMakeActive()); CHECK (e != nullptr, "hosted editor");
        if (e != nullptr) { e->addToDesktop (0); e->setVisible (true); pump (700); CHECK (e->getWidth() >= 825, "hosted editor size %d", e->getWidth()); }
    }
    juce::ignoreUnused (shots); plug->releaseResources();
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File shots = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]) : juce::File();
    if (shots != juce::File()) shots.createDirectory();
    const auto run = [] (const char* n, auto fn) { const int b = failures; fn(); std::printf ("[%s] %s\n", failures == b ? " OK " : "FAIL", n); std::fflush (stdout); };
    run ("Parameters and automation", testParameters); run ("State save / restore", testState); run ("Preset library", testPresets); run ("Processor, layouts, MPE interoperability", testProcessor);
    run ("Editor", [&] { testEditor (shots); }); run ("Built VST3 in a host", [&] { testHostedVst3 (shots); });
    std::printf ("\n%d checks, %d failures\n", checks, failures); return failures == 0 ? 0 : 1;
}
