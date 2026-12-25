#pragma once
#include "FactoryPresets.h"
#include <juce_audio_processors/juce_audio_processors.h>

/** Factory and user presets, favourites and navigation. Message thread only. */
class PresetManager : public juce::ChangeBroadcaster
{
public:
    struct Entry
    {
        juce::String name, category;
        int factoryIndex = -1; // -1 = user preset
        juce::File file;
        bool isFactory() const { return factoryIndex >= 0; }
        juce::String key() const { return (isFactory() ? "F:" : "U:") + name; }
    };

    PresetManager (juce::AudioProcessorValueTreeState&, juce::File folderOverride = {});

    const std::vector<Entry>& all() const { return entries; }
    void rescan();
    static juce::StringArray categories();

    void load (int index);
    void step (int delta, const std::vector<int>* order = nullptr); // previous / next, optionally inside a filtered list
    int currentIndex() const { return current; }
    juce::String currentName() const { return name; }
    bool isModified() const;

    /** All return an empty string on success, otherwise a message for the user. */
    juce::String save();                                            // overwrites the current user preset
    juce::String saveAs (const juce::String& newName, const juce::String& category);
    juce::String rename (int index, const juce::String& newName);
    juce::String remove (int index);

    bool isFavourite (int index) const { return favourites.contains (entries[(size_t) index].key()); }
    void toggleFavourite (int index);

    void restoreName (const juce::String& presetName, const juce::String& snapshotOfModified);
    juce::File folder() const { return directory; }

private:
    void apply (const float* values);
    void snapshot();
    juce::String write (const juce::File&, const juce::String& presetName, const juce::String& category);
    void saveFavourites() const;
    int find (const juce::String& n, bool factory) const;

    juce::AudioProcessorValueTreeState& state;
    juce::File directory;
    std::vector<Entry> entries;
    juce::StringArray favourites;
    juce::String name;
    int current = -1;
    std::array<float, ondes::P::count> reference {};
};
