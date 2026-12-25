#pragma once
#include "Widgets.h"

/** Every tab is a plain component that owns its sections. */
std::unique_ptr<juce::Component> createMainPanel (OndesProcessor&);
std::unique_ptr<juce::Component> createSynthesisPanel (OndesProcessor&);
std::unique_ptr<juce::Component> createExperimentalPanel (OndesProcessor&);
std::unique_ptr<juce::Component> createModulationPanel (OndesProcessor&);
std::unique_ptr<juce::Component> createArpPanel (OndesProcessor&);
std::unique_ptr<juce::Component> createSequencerPanel (OndesProcessor&);
std::unique_ptr<juce::Component> createEffectsPanel (OndesProcessor&);
std::unique_ptr<juce::Component> createMidiPanel (OndesProcessor&);

class PresetBrowser final : public juce::Component, private juce::ListBoxModel, private juce::ChangeListener
{
public:
    explicit PresetBrowser (OndesProcessor&);
    ~PresetBrowser() override;
    std::function<void()> onClose;
    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    const std::vector<int>& order() const { return shown; }
    void selectFilter (int);
private:
    enum class Ask { none, saveAs, rename, remove };
    int getNumRows() override { return (int) shown.size(); }
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
    void listBoxItemClicked (int, const juce::MouseEvent&) override;
    void returnKeyPressed (int row) override { if (juce::isPositiveAndBelow (row, (int) shown.size())) proc.presets.load (shown[(size_t) row]); }
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
    void refresh();
    void ask (Ask);
    void confirm();
    OndesProcessor& proc;
    juce::ListBox list;
    juce::TextEditor search, nameField;
    juce::ComboBox category;
    juce::TextButton save { "Save" }, saveAs { "Save As..." }, rename { "Rename..." }, remove { "Delete..." }, ok { "OK" }, cancel { "Cancel" }, close { "Close" };
    std::vector<std::unique_ptr<juce::TextButton>> filters;
    juce::Label message;
    std::vector<int> shown; int filter = 0; Ask asking = Ask::none; int subject = -1;
};
