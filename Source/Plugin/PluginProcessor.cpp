#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace ondes;

juce::AudioProcessorValueTreeState::ParameterLayout OndesProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (int i = 0; i < P::count; ++i)
    {
        const auto& p = paramInfo (i);
        const juce::ParameterID id { p.id, 1 };
        switch (p.kind)
        {
            case ParamKind::Choice:
                layout.add (std::make_unique<juce::AudioParameterChoice> (id, p.name, juce::StringArray::fromTokens (p.text, "|", ""), (int) p.def));
                break;
            case ParamKind::Bool:
                layout.add (std::make_unique<juce::AudioParameterBool> (id, p.name, p.def > 0.5f));
                break;
            case ParamKind::Int:
                layout.add (std::make_unique<juce::AudioParameterInt> (id, p.name, (int) p.min, (int) p.max, (int) p.def));
                break;
            case ParamKind::Float:
            {
                juce::NormalisableRange<float> range (p.min, p.max);
                if (p.centre != 0.0f) range.setSkewForCentre (p.centre);
                const juce::String unit (p.text);
                const bool percent = unit.isEmpty();
                const auto toText = [unit, percent] (float v, int) -> juce::String
                {
                    if (percent) return juce::String (juce::roundToInt (v * 100.0f)) + " %";
                    if (unit == "Hz" && v >= 1000.0f) return juce::String (v / 1000.0f, 2) + " kHz";
                    if (unit == "s" && v < 1.0f) return juce::String (juce::roundToInt (v * 1000.0f)) + " ms";
                    return juce::String (v, std::abs (v) < 100.0f ? 2 : 0) + " " + unit;
                };
                const auto fromText = [unit, percent] (const juce::String& t) -> float
                {
                    const float v = t.getFloatValue();
                    if (percent) return v * 0.01f;
                    if (unit == "Hz" && t.containsIgnoreCase ("k")) return v * 1000.0f;
                    if (unit == "s" && t.containsIgnoreCase ("ms")) return v * 0.001f;
                    return v;
                };
                layout.add (std::make_unique<juce::AudioParameterFloat> (id, p.name, range, p.def,
                    juce::AudioParameterFloatAttributes().withStringFromValueFunction (toText).withValueFromStringFunction (fromText)));
                break;
            }
        }
    }
    return layout;
}

OndesProcessor::OndesProcessor (juce::File presetFolder)
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "ONDES", createLayout()),
      presets (apvts, presetFolder)
{
    for (int i = 0; i < P::count; ++i)
    {
        values[(size_t) i] = apvts.getRawParameterValue (paramInfo (i).id);
        ranged[(size_t) i] = apvts.getParameter (paramInfo (i).id);
    }
    presets.load (0);
    startTimerHz (40);
}

OndesProcessor::~OndesProcessor() { stopTimer(); }

bool OndesProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto out = l.getMainOutputChannelSet();
    return l.getMainInputChannelSet().isDisabled() && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

void OndesProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    for (int i = 0; i < P::count; ++i) engine.setParam (i, values[(size_t) i]->load (std::memory_order_relaxed));
    engine.prepare (sampleRate, samplesPerBlock);
}

void OndesProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (buffer.getNumChannels() == 0) { midi.clear(); return; }

    for (int i = 0; i < P::count; ++i) engine.setParam (i, values[(size_t) i]->load (std::memory_order_relaxed));

    int count = 0;
    {
        const auto scope = guiFifo.read (guiFifo.getNumReady());
        scope.forEach ([&] (int i) { events[(size_t) count++] = guiEvents[(size_t) i]; });
    }
    for (const auto meta : midi) // juce::MidiBuffer is already ordered by sample position
    {
        if (count >= (int) events.size()) break;
        if (meta.numBytes < 2 || meta.numBytes > 3 || (meta.data[0] & 0x80) == 0 || meta.data[0] >= 0xF0) continue;
        events[(size_t) count++] = { juce::jlimit (0, juce::jmax (0, n - 1), meta.samplePosition), meta.data[0], meta.data[1], meta.numBytes > 2 ? meta.data[2] : (juce::uint8) 0 };
    }
    midi.clear();

    Transport t;
    if (auto* ph = getPlayHead())
        if (const auto pos = ph->getPosition())
            if (const auto bpm = pos->getBpm())
            {
                t.hasHost = true;
                t.bpm = *bpm;
                t.playing = pos->getIsPlaying() && pos->getPpqPosition().hasValue();
                t.ppq = pos->getPpqPosition().orFallback (0.0);
            }

    engine.process (buffer.getWritePointer (0), buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr, n, events.data(), count, t);
    for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, n);
}

void OndesProcessor::guiNote (int note, bool on, float velocity)
{
    const auto scope = guiFifo.write (1);
    scope.forEach ([&] (int i) { guiEvents[(size_t) i] = { 0, (juce::uint8) (on ? 0x90 : 0x80), (juce::uint8) note, (juce::uint8) juce::jlimit (1, 127, juce::roundToInt (velocity * 127.0f)) }; });
}

void OndesProcessor::flushToMessageThread()
{
    // Learned controllers already act inside the engine; here the host and the GUI catch up.
    Engine::CcMove m;
    std::array<float, P::count> latest;
    latest.fill (-1.0f);
    while (engine.popCcMove (m)) latest[(size_t) m.param] = m.value;
    for (int i = 0; i < P::count; ++i)
        if (latest[(size_t) i] >= 0.0f) ranged[(size_t) i]->setValueNotifyingHost (latest[(size_t) i]);

    // Letting go of Ribbon Hold returns the position to the centre.
    const bool hold = values[(size_t) P::rbHold]->load() > 0.5f;
    if (wasHolding && ! hold && values[(size_t) P::rbTouch]->load() < 0.5f) param (P::rbPos)->setValueNotifyingHost (0.5f);
    wasHolding = hold;
}

int OndesProcessor::ccFor (int id) const
{
    for (int i = 0; i < 128; ++i) if (engine.cc[(size_t) i].param.load() == id) return i;
    return -1;
}

void OndesProcessor::clearMapping (int id) { for (auto& s : engine.cc) if (s.param.load() == id) s.param.store (-1); }

void OndesProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto tree = apvts.copyState();
    tree.setProperty ("version", 1, nullptr);
    tree.setProperty ("presetName", presets.currentName(), nullptr);
    tree.setProperty ("presetModified", presets.isModified() ? "1" : "0", nullptr);
    tree.setProperty ("uiScale", uiScale, nullptr);
    tree.removeChild (tree.getChildWithName ("MIDIMAP"), nullptr);
    juce::ValueTree map ("MIDIMAP");
    for (int i = 0; i < 128; ++i)
    {
        const auto& s = engine.cc[(size_t) i];
        const int id = s.param.load();
        if (id < 0) continue;
        juce::ValueTree c ("CC");
        c.setProperty ("num", i, nullptr); c.setProperty ("param", paramInfo (id).id, nullptr);
        c.setProperty ("lo", s.lo.load(), nullptr); c.setProperty ("hi", s.hi.load(), nullptr); c.setProperty ("curve", s.shape.load(), nullptr);
        map.appendChild (c, nullptr);
    }
    tree.appendChild (map, nullptr);
    if (const auto xml = tree.createXml()) copyXmlToBinary (*xml, dest);
}

void OndesProcessor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    auto tree = juce::ValueTree::fromXml (*xml);

    for (auto& s : engine.cc) s.param.store (-1);
    const auto map = tree.getChildWithName ("MIDIMAP");
    for (const auto c : map)
    {
        const int num = c.getProperty ("num", -1), id = findParam (c.getProperty ("param").toString().toStdString());
        if (! juce::isPositiveAndBelow (num, 128) || id < 0) continue;
        auto& s = engine.cc[(size_t) num];
        s.lo = juce::jlimit (0.0f, 1.0f, (float) c.getProperty ("lo", 0.0f)); s.hi = juce::jlimit (0.0f, 1.0f, (float) c.getProperty ("hi", 1.0f));
        s.shape = juce::jlimit (-1.0f, 1.0f, (float) c.getProperty ("curve", 0.0f)); s.param = id;
    }
    tree.removeChild (map, nullptr);
    uiScale = juce::jlimit (0.75f, 1.5f, (float) tree.getProperty ("uiScale", 1.0f));
    apvts.replaceState (tree);
    param (P::rbTouch)->setValueNotifyingHost (0.0f); // a saved session never opens with a finger on the ribbon
    if (values[(size_t) P::rbHold]->load() < 0.5f) param (P::rbPos)->setValueNotifyingHost (0.5f);
    presets.restoreName (tree.getProperty ("presetName", "Init").toString(), tree.getProperty ("presetModified", "0").toString());
}

juce::AudioProcessorEditor* OndesProcessor::createEditor() { return new OndesEditor (*this); }

#ifndef ONDES_NO_PLUGIN_ENTRY
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new OndesProcessor(); }
#endif
