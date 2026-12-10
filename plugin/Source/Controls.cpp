#include "Controls.h"
#include <DtFontData.h>

using namespace DtStyle;

// ------------------------------------------------------------------------------------------------ fonts

namespace
{
    juce::Typeface::Ptr load (const char* data, int size)
    {
        return juce::Typeface::createSystemTypefaceFor (data, (size_t) size);
    }
    struct Faces
    {
        juce::Typeface::Ptr regular = load (DtFontData::SpaceGroteskRegular_ttf, DtFontData::SpaceGroteskRegular_ttfSize);
        juce::Typeface::Ptr medium  = load (DtFontData::SpaceGroteskMedium_ttf, DtFontData::SpaceGroteskMedium_ttfSize);
        juce::Typeface::Ptr title   = load (DtFontData::MarcellusRegular_ttf, DtFontData::MarcellusRegular_ttfSize);
    };
    Faces& faces() { static Faces f; return f; }

    juce::Font make (juce::Typeface::Ptr face, float size, float spacing)
    {
        // If a font could not be read for any reason, fall back to the system font rather than draw nothing.
        juce::FontOptions o = face != nullptr ? juce::FontOptions (face) : juce::FontOptions();
        juce::Font f (o.withPointHeight (size));
        if (spacing > 0.0f)
            f = f.withExtraKerningFactor (spacing / f.getHeight());
        return f;
    }
}

juce::Font DtStyle::font (float size, bool medium, float spacing)
{
    return make (medium ? faces().medium : faces().regular, size, spacing);
}

juce::Font DtStyle::titleFont()
{
    return make (faces().title, titleSize, titleSpacing);
}

// ------------------------------------------------------------------------------------------------ look

DtLookAndFeel::DtLookAndFeel()
{
    setColour (juce::PopupMenu::backgroundColourId, menu());
    setColour (juce::PopupMenu::textColourId, text());
    setColour (juce::PopupMenu::highlightedBackgroundColourId, lampFill());
    setColour (juce::PopupMenu::highlightedTextColourId, text());
    // The closed menu's own label stays invisible: drawComboBox writes the (shortened) name itself.
    setColour (juce::ComboBox::textColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::backgroundColourId, panel());
    setColour (juce::ComboBox::outlineColourId, gold());
    setColour (juce::ComboBox::arrowColourId, gold());
    setColour (juce::BubbleComponent::backgroundColourId, menu());
    setColour (juce::BubbleComponent::outlineColourId, gold());
    setColour (juce::Label::textColourId, text());
}

void DtLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end,
                                      juce::Slider&)
{
    const auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
    const float u = juce::jmin (r.getWidth(), r.getHeight()) / 62.0f;     // one panel unit
    const auto c = r.getCentre();
    auto disc = [&] (float radius, juce::Colour fill, juce::Colour line, float lw)
    {
        g.setColour (fill);
        g.fillEllipse (c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f);
        g.setColour (line);
        g.drawEllipse (c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f, lw);
    };
    disc (22.0f * u, skirt(), skirtLine(), 1.2f * u);
    disc (16.0f * u, cap(), capLine(), 0.8f * u);

    const float a = start + pos * (end - start);
    const float sx = std::sin (a), sy = -std::cos (a);
    juce::Path p;
    p.startNewSubPath (c.x + 5.0f * u * sx, c.y + 5.0f * u * sy);
    p.lineTo (c.x + 15.0f * u * sx, c.y + 15.0f * u * sy);
    g.setColour (pointer());
    g.strokePath (p, juce::PathStrokeType (2.0f * u, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void DtLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h).reduced (0.5f);
    g.setColour (gold());
    g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 0.8f);
    juce::Path chevron;
    const float cx = (float) w - 13.0f, cy = (float) h * 0.5f;
    chevron.startNewSubPath (cx - 4.0f, cy - 2.5f);
    chevron.lineTo (cx, cy + 2.5f);
    chevron.lineTo (cx + 4.0f, cy - 2.5f);
    g.strokePath (chevron, juce::PathStrokeType (0.9f));
    // the chosen name, centred in the room left of the chevron
    textIn (g, box.getText().toUpperCase(), comboFont(), (float) (w - 14) * 0.5f, (float) h * 0.5f + 4.0f, text(), juce::Justification::centred);
}

void DtLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBorderSize (juce::BorderSize<int> (0));
    label.setBounds (0, 0, box.getWidth() - 14, box.getHeight());
    label.setJustificationType (juce::Justification::centred);
    label.setFont (comboFont());
}

// ------------------------------------------------------------------------------------------------ knob

DtKnob::DtKnob (juce::AudioProcessorValueTreeState& state, const char* paramId)
    : juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox)
{
    setRotaryParameters (juce::degreesToRadians (-135.0f), juce::degreesToRadians (135.0f), true);
    setVelocityBasedMode (false);
    setMouseDragSensitivity (180);
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, paramId, *this);
    if (auto* p = state.getParameter (paramId))
        setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));   // double-click: back to default
}

// ------------------------------------------------------------------------------------------------ switches

DtSwitch::DtSwitch (juce::RangedAudioParameter& p, juce::StringArray l, Kind k)
    : param (p), labels (std::move (l)), kind (k),
      attachment (p, [this] (float v) { selected = juce::roundToInt (v); repaint(); }, nullptr)
{
    attachment.sendInitialUpdate();
}

void DtSwitch::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const int n = labels.size();
    const auto f = labelFont();

    if (kind == Kind::Option)
    {
        const bool on = selected == 1;
        drawLamp (g, b.getX() + lampX, b.getCentreY(), on, on ? 3.2f : 3.0f);
        textIn (g, labels[0], f, b.getX() + labelX, b.getCentreY() + 4.0f, on ? text() : soft(), juce::Justification::centredLeft);
        return;
    }

    const auto r = b.reduced (0.5f);
    g.setColour (gold());
    g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 0.7f);
    const float cw = r.getWidth() / (float) n;
    for (int i = 1; i < n; ++i)
        g.fillRect (r.getX() + cw * (float) i - 0.35f, r.getY() + 0.5f, 0.7f, r.getHeight() - 1.0f);
    for (int i = 0; i < n; ++i)
    {
        const bool on = selected == i;
        const float cx = r.getX() + cw * ((float) i + 0.5f) + (on ? 5.0f : 0.0f), cy = r.getCentreY();
        textIn (g, labels[i], f, cx, cy + 4.0f, on ? text() : muted(), juce::Justification::centred);
        if (on) drawLamp (g, cx - widthOf (labels[i], f) * 0.5f - 7.0f, cy, true, 2.2f);
    }
}

void DtSwitch::mouseDown (const juce::MouseEvent& e)
{
    if (! isEnabled()) return;
    const int n = labels.size();
    if (kind == Kind::Option)
    {
        attachment.setValueAsCompleteGesture (selected == 1 ? 0.0f : 1.0f);
        return;
    }
    attachment.setValueAsCompleteGesture ((float) juce::jlimit (0, n - 1, (int) ((float) e.x / (float) getWidth() * (float) n)));
}
