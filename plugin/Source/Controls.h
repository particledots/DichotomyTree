// The panel's own controls: knobs, switches (a pill row and option lamps) and the look of menus and pop-ups.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Style.h"

class DtLookAndFeel : public juce::LookAndFeel_V4
{
public:
    DtLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return comboFont(); }
    juce::Font getPopupMenuFont() override { return DtStyle::font (13.0f); }
    juce::Font getLabelFont (juce::Label&) override { return DtStyle::font (11.0f, false, 1.0f); }

    // The closed menu's text (in capitals): its font, and the room it has inside a menu of this width (panel units).
    static juce::Font comboFont() { return DtStyle::font (11.0f, false, 1.0f); }
    static float comboRoom (int boxWidth) { return (float) boxWidth - 14.0f - 12.0f; }
};

// A knob bound to one parameter: a black skirt with a cream cap and a dark pointer line. Its gold range arc is part of
// the panel's fixed artwork. The bounds are the arc's square (62 x 62 units), so the whole ring can be grabbed.
class DtKnob : public juce::Slider
{
public:
    DtKnob (juce::AudioProcessorValueTreeState&, const char* paramId);
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

// A switch bound to one parameter, drawn in one of two ways:
//   Pill:   a row of choices in a gold pill; the chosen one is lit by a blue lamp.
//   Option: one on/off lamp with its label.
class DtSwitch : public juce::Component
{
public:
    enum class Kind { Pill, Option };
    DtSwitch (juce::RangedAudioParameter&, juce::StringArray labels, Kind kind);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    const juce::StringArray& getLabels() const { return labels; }
    Kind getKind() const { return kind; }
    static juce::Font labelFont() { return DtStyle::font (11.0f, false, 1.3f); }
    static constexpr float lampX = 9.0f, labelX = 19.0f;      // Option: lamp centre and label start

private:
    juce::RangedAudioParameter& param;
    juce::StringArray labels;
    Kind kind;
    int selected = 0;
    juce::ParameterAttachment attachment;
};
