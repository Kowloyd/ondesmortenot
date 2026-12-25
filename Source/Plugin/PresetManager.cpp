#include "PresetManager.h"

using namespace ondes;

namespace
{
constexpr auto extension = ".ondespreset";
juce::String utf8 (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }
juce::String legalName (const juce::String& n) { return juce::File::createLegalFileName (n.trim()).substring (0, 80).trim(); }
}

PresetManager::PresetManager (juce::AudioProcessorValueTreeState& s, juce::File folderOverride)
    : state (s),
      directory (folderOverride != juce::File() ? folderOverride
                     : juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                          #if JUCE_MAC
                           .getChildFile ("Application Support")
                          #endif
                           .getChildFile ("ONDES").getChildFile ("Presets"))
{
    favourites.addLines (directory.getSiblingFile ("Favourites.txt").loadFileAsString());
    favourites.removeEmptyStrings();
    rescan();
    name = "Init";
    snapshot();
}

juce::StringArray PresetManager::categories()
{
    juce::StringArray c;
    for (int i = 0; i < kNumCategories; ++i) c.add (utf8 (categoryName (i)));
    return c;
}

void PresetManager::rescan()
{
    entries.clear();
    for (int i = 0; i < kNumFactoryPresets; ++i)
        entries.push_back ({ utf8 (factoryPreset (i).name), utf8 (categoryName (factoryPreset (i).category)), i, {} });

    auto files = directory.findChildFiles (juce::File::findFiles, true, juce::String ("*") + extension);
    files.sort();
    for (auto& f : files)
        if (auto xml = juce::parseXML (f); xml != nullptr && xml->hasTagName ("ONDESPRESET"))
            entries.push_back ({ xml->getStringAttribute ("name", f.getFileNameWithoutExtension()), xml->getStringAttribute ("category", "User"), -1, f });
    current = -1;
    for (size_t i = 0; i < entries.size(); ++i) if (entries[i].name == name) { current = (int) i; break; }
    sendChangeMessage();
}

int PresetManager::find (const juce::String& n, bool factory) const
{
    for (size_t i = 0; i < entries.size(); ++i) if (entries[i].isFactory() == factory && entries[i].name.equalsIgnoreCase (n)) return (int) i;
    return -1;
}

void PresetManager::apply (const float* v)
{
    for (int i = 0; i < P::count; ++i)
    {
        if (! isPresetParam (i)) continue;
        auto* p = state.getParameter (paramInfo (i).id);
        const float n = p->convertTo0to1 (v[i]);
        if (! juce::approximatelyEqual (p->getValue(), n)) p->setValueNotifyingHost (n);
    }
}

void PresetManager::snapshot() { for (int i = 0; i < P::count; ++i) reference[(size_t) i] = state.getRawParameterValue (paramInfo (i).id)->load(); }

bool PresetManager::isModified() const
{
    for (int i = 0; i < P::count; ++i)
        if (isPresetParam (i))
        {
            const auto& p = paramInfo (i);
            if (std::abs (state.getRawParameterValue (p.id)->load() - reference[(size_t) i]) > 1.0e-4f * (p.max - p.min)) return true;
        }
    return false;
}

void PresetManager::load (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) entries.size())) return;
    const auto e = entries[(size_t) index];
    float v[P::count];
    for (int i = 0; i < P::count; ++i) v[i] = paramInfo (i).def;

    if (e.isFactory()) loadFactoryPreset (e.factoryIndex, v);
    else
    {
        const auto xml = juce::parseXML (e.file);
        if (xml == nullptr) { rescan(); return; } // deleted or damaged behind our back
        for (auto* c : xml->getChildWithTagNameIterator ("P"))
            if (const int id = findParam (c->getStringAttribute ("id").toStdString()); id >= 0)
                v[id] = juce::jlimit (paramInfo (id).min, paramInfo (id).max, (float) c->getDoubleAttribute ("v", paramInfo (id).def));
    }
    apply (v);
    current = index;
    name = e.name;
    snapshot();
    sendChangeMessage();
}

void PresetManager::step (int delta, const std::vector<int>* order)
{
    const int n = order != nullptr ? (int) order->size() : (int) entries.size();
    if (n == 0) return;
    int pos = current;
    if (order != nullptr) { const auto it = std::find (order->begin(), order->end(), current); pos = it == order->end() ? (delta > 0 ? -1 : 0) : (int) std::distance (order->begin(), it); }
    else if (pos < 0) pos = delta > 0 ? -1 : 0;
    pos = ((pos + delta) % n + n) % n;
    load (order != nullptr ? (*order)[(size_t) pos] : pos);
}

juce::String PresetManager::write (const juce::File& f, const juce::String& n, const juce::String& category)
{
    juce::XmlElement xml ("ONDESPRESET");
    xml.setAttribute ("version", 1);
    xml.setAttribute ("name", n);
    xml.setAttribute ("category", category);
    for (int i = 0; i < P::count; ++i)
        if (isPresetParam (i))
        {
            auto* c = xml.createNewChildElement ("P");
            c->setAttribute ("id", paramInfo (i).id);
            c->setAttribute ("v", (double) state.getRawParameterValue (paramInfo (i).id)->load());
        }
    if (! f.getParentDirectory().createDirectory() || ! xml.writeTo (f)) return "The preset could not be written to " + f.getParentDirectory().getFullPathName();
    name = n;
    rescan();
    current = find (n, false);
    snapshot();
    sendChangeMessage();
    return {};
}

juce::String PresetManager::save()
{
    if (current < 0 || entries[(size_t) current].isFactory()) return "Factory presets cannot be overwritten. Use Save As.";
    const auto e = entries[(size_t) current];
    return write (e.file, e.name, e.category);
}

juce::String PresetManager::saveAs (const juce::String& newName, const juce::String& category)
{
    const auto n = legalName (newName);
    if (n.isEmpty()) return "Please enter a name.";
    if (find (n, true) >= 0) return "A factory preset already has this name.";
    if (find (n, false) >= 0) return "You already have a preset with this name.";
    return write (directory.getChildFile (n + extension), n, category);
}

juce::String PresetManager::rename (int index, const juce::String& newName)
{
    if (! juce::isPositiveAndBelow (index, (int) entries.size()) || entries[(size_t) index].isFactory()) return "Only user presets can be renamed.";
    const auto e = entries[(size_t) index];
    const auto n = legalName (newName);
    if (n.isEmpty()) return "Please enter a name.";
    if (n == e.name) return {};
    if (find (n, true) >= 0 || (find (n, false) >= 0 && ! n.equalsIgnoreCase (e.name))) return "This name is already in use.";
    auto xml = juce::parseXML (e.file);
    if (xml == nullptr) return "The preset file could not be read.";
    xml->setAttribute ("name", n);
    const auto target = directory.getChildFile (n + extension);
    if (! xml->writeTo (target)) return "The preset could not be written.";
    if (target != e.file) e.file.deleteFile();
    if (favourites.contains (e.key())) { favourites.removeString (e.key()); favourites.add ("U:" + n); saveFavourites(); }
    if (current == index) name = n;
    rescan();
    return {};
}

juce::String PresetManager::remove (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) entries.size()) || entries[(size_t) index].isFactory()) return "Only user presets can be deleted.";
    const auto e = entries[(size_t) index];
    if (! e.file.deleteFile()) return "The preset could not be deleted.";
    favourites.removeString (e.key());
    saveFavourites();
    rescan();
    return {};
}

void PresetManager::toggleFavourite (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) entries.size())) return;
    const auto k = entries[(size_t) index].key();
    if (favourites.contains (k)) favourites.removeString (k); else favourites.add (k);
    saveFavourites();
    sendChangeMessage();
}

void PresetManager::saveFavourites() const
{
    if (directory.createDirectory()) directory.getSiblingFile ("Favourites.txt").replaceWithText (favourites.joinIntoString ("\n"));
}

void PresetManager::restoreName (const juce::String& n, const juce::String& modified)
{
    name = n;
    current = find (n, true) >= 0 ? find (n, true) : find (n, false);
    snapshot();
    if (modified == "1") reference[(size_t) P::masterVol] += 1000.0f; // keep showing "edited" after a session reload
    sendChangeMessage();
}
