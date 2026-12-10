// The Dichotomy Tree panel, in the gold "sections" look of Anamnesis 0.3.1. Laid out at 680 x 558 units and scaled to
// the window by the Zoom menu (75% to 200%).
//
// Drawing is split in two so the panel stays light to draw:
//   - the fixed artwork (frames, titles, labels, knob arcs, the fixed flow lines) is a child component drawn once into
//     a stored picture (again only when the window opens or the zoom changes);
//   - 30 times a second only what has changed is redrawn: the A/B lamps, the chance texts, the flow lines that come
//     and go, and the CC and Seed labels.

#pragma once

#include "PluginProcessor.h"
#include "Controls.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <vector>

class DtPanel final : public juce::Component, private juce::Timer
{
public:
    static constexpr int W = DtStyle::panelW, H = DtStyle::panelH;
    explicit DtPanel (DichotomyAudioProcessor&);
    ~DtPanel() override;
    void paintOverChildren (juce::Graphics&) override;

    std::function<void (int)> onZoomChosen;
    juce::ComboBox& getZoomMenu() { return zoomMenu; }

    // ---- also used by the check program ---------------------------------------------------------------------------
    struct Text
    {
        juce::String text;
        float x, y;                 // y = baseline
        int align;                  // -1 starts at x, 0 centred on x, 1 ends at x
        float size;
        bool medium;
        float spacing;
        juce::Colour colour;
        juce::Rectangle<float> area() const;   // where its letters are (panel units)
    };
    static std::vector<Text> fixedTexts();       // drawn into the stored picture
    std::vector<Text> liveTexts() const;         // drawn on top when they change

    struct Frame { float x, y, w, h; const char* title; };
    static const std::vector<Frame>& frames();
    static juce::Array<juce::Rectangle<int>> liveAreas();
    juce::Component& getBackdrop() { return backdrop; }
    static constexpr float knobY = 194.0f, knobRing = 31.0f, gateX[2] = { 175.0f, 505.0f };

    void refresh();                 // what the timer does
    bool lampLit (int output) const { return state.lamp[output]; }

private:
    struct Backdrop : public juce::Component
    {
        explicit Backdrop (DtPanel& p) : owner (p) {}
        void paint (juce::Graphics& g) override { owner.paintBackdrop (g); }
        DtPanel& owner;
    };

    // Everything the live drawing depends on.
    struct State
    {
        bool lamp[dichotomy::kNumOutputs] = {};
        int  chance[2] = { 50, 50 };
        bool toggle[2] = {};
        bool cv[2] = {};
        bool linked = true;         // gate 2 hears gate 1
        bool notesOff = false, ccOff = true, seedOff = true;
    };

    DichotomyAudioProcessor& proc;
    juce::AudioProcessorValueTreeState& apvts;
    DtLookAndFeel lnf;
    Backdrop backdrop { *this };

    juce::ComboBox inBox[2], cvBox[2], noteBox[4], channelBox, seedBox, zoomMenu;
    std::vector<std::unique_ptr<juce::ComboBoxParameterAttachment>> attachments;
    std::vector<std::unique_ptr<DtSwitch>> switches;
    std::vector<std::unique_ptr<DtKnob>> knobs;

    State state;
    int seenHits[dichotomy::kNumOutputs] = {};
    int blink[dichotomy::kNumOutputs] = {};

    void timerCallback() override { refresh(); }
    State readState();
    void paintBackdrop (juce::Graphics&);
    void combo (juce::ComboBox&, const char* name, const char* id, juce::Rectangle<int>);
    void switchFor (const char* id, juce::StringArray labels, juce::Rectangle<int>, DtSwitch::Kind);
    void knob (const char* id, const char* name, float cx);
};

class DichotomyAudioProcessorEditor final : public juce::AudioProcessorEditor
{
public:
    explicit DichotomyAudioProcessorEditor (DichotomyAudioProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    DtPanel& getPanel() { return panel; }
    void applyZoom (int zoomIndex);

private:
    DichotomyAudioProcessor& proc;
    DtPanel panel;
};
