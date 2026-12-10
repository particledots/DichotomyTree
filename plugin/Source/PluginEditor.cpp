#include "PluginEditor.h"
#include "Parameters.h"

using namespace DtStyle;
using namespace dichotomy;

namespace
{
    // Panel units. The two gates are centred on gateX; their outputs are 75 either side.
    constexpr float kLampY = 316.0f, kFork = 75.0f;
    constexpr float kCol[4] = { 100.0f, 250.0f, 430.0f, 580.0f };      // 1A, 1B, 2A, 2B
    constexpr float kCvX[2] = { 280.0f, 610.0f };
    constexpr int kBlinkFrames = 3;                                     // a very short trigger shows for 0.1 s

    void line (juce::Graphics& g, std::initializer_list<juce::Point<float>> pts, float w = 1.1f)
    {
        juce::Path p;
        bool first = true;
        for (const auto& q : pts)
        {
            if (first) p.startNewSubPath (q); else p.lineTo (q);
            first = false;
        }
        g.setColour (gold());
        g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::curved));
    }

    void dotted (juce::Graphics& g, juce::Point<float> a, juce::Point<float> b)
    {
        juce::Path p, d;
        p.startNewSubPath (a);
        p.lineTo (b);
        const float dash[2] = { 2.5f, 3.5f };
        juce::PathStrokeType (0.9f).createDashedStroke (d, p, dash, 2);
        g.setColour (gold());
        g.fillPath (d);
    }

    void node (juce::Graphics& g, float x, float y)
    {
        g.setColour (gold());
        g.fillEllipse (x - 2.4f, y - 2.4f, 4.8f, 4.8f);
    }

    void draw (juce::Graphics& g, const DtPanel::Text& t, float alpha = 1.0f)
    {
        const auto just = t.align < 0 ? juce::Justification::centredLeft
                        : t.align > 0 ? juce::Justification::centredRight : juce::Justification::centred;
        textIn (g, t.text, font (t.size, t.medium, t.spacing), t.x, t.y, t.colour.withMultipliedAlpha (alpha), just);
    }

    // A menu with its notes gathered by octave. The item numbers stay in the parameter's order.
    void addNotes (juce::PopupMenu& root, const juce::StringArray& names)
    {
        const int first = names.size() - 128;
        for (int i = 0; i < first; ++i) root.addItem (i + 1, names[i]);
        for (int base = 0; base < 128; base += 12)
        {
            juce::PopupMenu octave;
            const int end = juce::jmin (base + 12, 128);
            for (int n = base; n < end; ++n) octave.addItem (first + n + 1, names[first + n]);
            root.addSubMenu (names[first + base] + " to " + names[first + end - 1], octave);
        }
    }

    void addGroups (juce::PopupMenu& root, int firstValue, int lastValue, int groupSize, int idOfFirst, const juce::String& prefix)
    {
        for (int a = firstValue; a <= lastValue;)
        {
            const int b = juce::jmin (lastValue, (a / groupSize) * groupSize + groupSize - 1);
            juce::PopupMenu sub;
            for (int v = a; v <= b; ++v) sub.addItem (idOfFirst + v - firstValue, prefix + juce::String (v));
            root.addSubMenu (prefix + juce::String (a) + " to " + prefix + juce::String (b), sub);
            a = b + 1;
        }
    }
}

// ================================================================================================ texts and places

juce::Rectangle<float> DtPanel::Text::area() const
{
    const float w = widthOf (text, font (size, medium, spacing));
    const float left = align < 0 ? x : (align > 0 ? x - w : x - w * 0.5f);
    return { left, y - size * 0.8f, w, size * 1.0f };
}

const std::vector<DtPanel::Frame>& DtPanel::frames()
{
    static const std::vector<Frame> f = {
        { 14.5f, 52.5f, 651, 66, "INPUTS" },
        { 14.5f, 136.5f, 320, 210, "GATE 1" }, { 345.5f, 136.5f, 320, 210, "GATE 2" },
        { 14.5f, 364.5f, 651, 122, "OUTPUTS" },
        { 14.5f, 504.5f, 651, 42, "REPEAT" } };
    return f;
}

std::vector<DtPanel::Text> DtPanel::fixedTexts()
{
    std::vector<Text> t = {
        { "PARTICLEDOTS", 22.0f, 29.0f, -1, 11.0f, false, 2.5f, muted() },
        { "GATE 1 TRIGGER", gateX[0], 75.0f, 0, 11.0f, false, 1.3f, text() },
        { "GATE 2 TRIGGER", gateX[1], 75.0f, 0, 11.0f, false, 1.3f, text() },
        { "CV FROM CC", kCvX[0], 176.0f, 0, 11.0f, false, 1.3f, text() },
        { "CV FROM CC", kCvX[1], 176.0f, 0, 11.0f, false, 1.3f, text() },
        { "SEND AS", 224.0f, 470.0f, 1, 11.0f, false, 2.0f, goldText() },
        { "CHANNEL", 492.0f, 470.0f, -1, 11.0f, false, 1.3f, text() },
        { "SAME SONG POSITION GIVES THE SAME COIN TOSS", 648.0f, 529.5f, 1, 11.0f, false, 1.0f, muted() } };
    for (int g = 0; g < 2; ++g)
    {
        t.push_back ({ "A", gateX[g] - kFork - 17.0f, 320.0f, 0, 13.0f, true, 0.0f, text() });
        t.push_back ({ "B", gateX[g] + kFork + 17.0f, 320.0f, 0, 13.0f, true, 0.0f, text() });
    }
    for (const auto& f : frames())
        t.push_back ({ f.title, f.x + 18.0f, f.y + 4.0f, -1, 11.0f, true, 2.2f, goldText() });
    return t;
}

std::vector<DtPanel::Text> DtPanel::liveTexts() const
{
    std::vector<Text> t;
    for (int g = 0; g < 2; ++g)
    {
        const float cx = gateX[g];
        if (! state.toggle[g])       // with Toggle on the knob is "how often it switches", so its ends are not A and B
        {
            t.push_back ({ "A", cx - 31.0f, 229.0f, 0, 11.0f, false, 1.3f, muted() });
            t.push_back ({ "B", cx + 31.0f, 229.0f, 0, 11.0f, false, 1.3f, muted() });
        }
        t.push_back ({ state.toggle[g] ? "CHANCE TO SWITCH" : "CHANCE OF B", cx, 246.0f, 0, 11.0f, false, 1.3f, text() });
        t.push_back ({ juce::String (state.chance[g]) + "%", cx, 261.0f, 0, 11.0f, false, 1.3f, muted() });
    }
    for (int o = 0; o < 4; ++o)
        t.push_back ({ "CC " + juce::String (kCcNumber[o]), kCol[o] + 8.0f, 433.0f, -1, 11.0f, false, 1.0f,
                       muted().withAlpha (state.ccOff ? dimAlpha : 1.0f) });
    t.push_back ({ "SEED", 214.0f, 529.5f, 1, 11.0f, false, 1.3f, text().withAlpha (state.seedOff ? dimAlpha : 1.0f) });
    return t;
}

juce::Array<juce::Rectangle<int>> DtPanel::liveAreas()
{
    juce::Array<juce::Rectangle<int>> a;
    for (int o = 0; o < 4; ++o) a.add ({ (int) kCol[o] - 12, 304, 24, 24 });          // 0..3: the lamps
    for (int g = 0; g < 2; ++g) a.add ({ (int) gateX[g] - 72, 218, 144, 47 });        // 4, 5: the chance texts
    a.add ({ 244, 89, 192, 12 });                                                     // 6: gate 2 hears gate 1
    for (int g = 0; g < 2; ++g) a.add ({ (int) gateX[g] + 31, 192, 35, 6 });          // 7, 8: the CV lines
    a.add ({ 106, 422, 540, 15 });                                                    // 9: the CC numbers
    a.add ({ 176, 518, 40, 15 });                                                     // 10: SEED
    return a;
}

// ================================================================================================ panel

DtPanel::DtPanel (DichotomyAudioProcessor& p) : proc (p), apvts (p.getValueTreeState())
{
    setLookAndFeel (&lnf);

    // The fixed artwork, drawn once into a stored picture
    backdrop.setBounds (0, 0, W, H);
    backdrop.setInterceptsMouseClicks (false, false);
    backdrop.setBufferedToImage (true);
    addAndMakeVisible (backdrop);

    // Menus
    addNotes (*inBox[0].getRootMenu(), DtParams::input1Names());
    addNotes (*inBox[1].getRootMenu(), DtParams::input2Names());
    for (int g = 0; g < 2; ++g)
    {
        cvBox[g].getRootMenu()->addItem (1, "Off");
        addGroups (*cvBox[g].getRootMenu(), 1, kMaxCvCc, 20, 2, "CC ");
        for (int side = 0; side < 2; ++side) addNotes (*noteBox[g * 2 + side].getRootMenu(), DtParams::outputNames());
    }
    for (int c = 1; c <= 16; ++c) channelBox.addItem (juce::String (c), c);
    addGroups (*seedBox.getRootMenu(), 1, 99, 10, 1, "");

    static const char* const inName[2] = { "Gate 1 Trigger", "Gate 2 Trigger" };
    static const char* const cvName[2] = { "Gate 1 CV from CC", "Gate 2 CV from CC" };
    static const char* const noteMenu[4] = { "Gate 1 A Note", "Gate 1 B Note", "Gate 2 A Note", "Gate 2 B Note" };
    for (int g = 0; g < 2; ++g)
    {
        const auto& id = DtParams::gate[g];
        const int cx = (int) gateX[g];
        combo (inBox[g], inName[g], id.in, { cx - 73, 84, 146, 22 });
        knob (id.chance, g == 0 ? "Gate 1 Chance" : "Gate 2 Chance", gateX[g]);
        switchFor (id.toggle, { "TOGGLE" }, { g == 0 ? 36 : 366, 173, 96, 20 }, DtSwitch::Kind::Option);
        switchFor (id.latch, { "LATCH" }, { g == 0 ? 36 : 366, 199, 96, 20 }, DtSwitch::Kind::Option);
        combo (cvBox[g], cvName[g], id.cv, { (int) kCvX[g] - 39, 184, 78, 22 });
        combo (noteBox[g * 2],     noteMenu[g * 2],     id.noteA, { (int) kCol[g * 2] - 48, 394, 96, 22 });
        combo (noteBox[g * 2 + 1], noteMenu[g * 2 + 1], id.noteB, { (int) kCol[g * 2 + 1] - 48, 394, 96, 22 });
    }
    switchFor (DtParams::sendAs, { "NOTE", "CC", "BOTH" }, { 235, 454, 210, 23 }, DtSwitch::Kind::Pill);
    combo (channelBox, "MIDI Out Channel", DtParams::outChannel, { 563, 454, 66, 23 });
    switchFor (DtParams::repeatable, { "REPEATABLE" }, { 35, 515, 112, 20 }, DtSwitch::Kind::Option);
    combo (seedBox, "Seed", DtParams::seed, { 224, 514, 76, 22 });

    for (int i = 0; i < DichotomyAudioProcessor::kNumZooms; ++i)
        zoomMenu.addItem ("Zoom " + juce::String (juce::roundToInt (DichotomyAudioProcessor::kZooms[i] * 100.0f)) + "%", i + 1);
    zoomMenu.setSelectedId (proc.getZoom() + 1, juce::dontSendNotification);
    zoomMenu.setBounds (560, 14, 104, 22);
    zoomMenu.setName ("Zoom");
    zoomMenu.onChange = [this]
    {
        const int z = zoomMenu.getSelectedId() - 1;
        if (z >= 0 && onZoomChosen) onZoomChosen (z);
    };
    addAndMakeVisible (zoomMenu);

    setSize (W, H);
    for (int o = 0; o < 4; ++o) seenHits[o] = proc.getDisplay().hits[o].load();
    refresh();
    startTimerHz (30);
}

DtPanel::~DtPanel() { stopTimer(); setLookAndFeel (nullptr); }

void DtPanel::combo (juce::ComboBox& b, const char* name, const char* id, juce::Rectangle<int> r)
{
    attachments.push_back (std::make_unique<juce::ComboBoxParameterAttachment> (*apvts.getParameter (id), b));
    b.setBounds (r);
    b.setName (name);
    b.setComponentID (id);
    addAndMakeVisible (b);
}

void DtPanel::switchFor (const char* id, juce::StringArray labels, juce::Rectangle<int> r, DtSwitch::Kind kind)
{
    switches.push_back (std::make_unique<DtSwitch> (*apvts.getParameter (id), std::move (labels), kind));
    auto& s = *switches.back();
    s.setBounds (r);
    s.setName (id);
    s.setComponentID (id);
    addAndMakeVisible (s);
}

void DtPanel::knob (const char* id, const char* name, float cx)
{
    knobs.push_back (std::make_unique<DtKnob> (apvts, id));
    auto& k = *knobs.back();
    k.setBounds ((int) cx - 31, (int) knobY - 31, 62, 62);
    k.setName (name);
    k.setComponentID (id);
    addAndMakeVisible (k);
}

DtPanel::State DtPanel::readState()
{
    auto v = [&] (const char* id) { return juce::roundToInt (apvts.getRawParameterValue (id)->load()); };
    const DtDisplay& d = proc.getDisplay();
    State s;
    for (int o = 0; o < 4; ++o)
    {
        const int h = d.hits[o].load();
        if (h != seenHits[o]) { seenHits[o] = h; blink[o] = kBlinkFrames; }
        s.lamp[o] = d.on[o].load() || blink[o] > 0;
        if (blink[o] > 0) --blink[o];
    }
    for (int g = 0; g < 2; ++g)
    {
        const auto& id = DtParams::gate[g];
        s.cv[g] = v (id.cv) > 0;
        const float cv = s.cv[g] ? d.cv[g].load() : 0.0f;
        s.chance[g] = juce::jlimit (0, 100, juce::roundToInt ((float) v (id.chance) + 100.0f * cv));
        s.toggle[g] = v (id.toggle) != 0;
    }
    s.linked = v (DtParams::gate[1].in) == 0;
    s.notesOff = v (DtParams::sendAs) == sendCc;
    s.ccOff = v (DtParams::sendAs) == sendNote;
    s.seedOff = v (DtParams::repeatable) == 0;
    return s;
}

void DtPanel::refresh()
{
    const State s = readState();
    const State was = state;
    state = s;
    const auto areas = liveAreas();
    for (int o = 0; o < 4; ++o)
        if (s.lamp[o] != was.lamp[o]) repaint (areas[o]);
    for (int g = 0; g < 2; ++g)
    {
        if (s.chance[g] != was.chance[g] || s.toggle[g] != was.toggle[g]) repaint (areas[4 + g]);
        if (s.cv[g] != was.cv[g]) repaint (areas[7 + g]);
    }
    if (s.linked != was.linked) repaint (areas[6]);
    if (s.ccOff != was.ccOff) repaint (areas[9]);
    if (s.seedOff != was.seedOff) repaint (areas[10]);

    // A control that does nothing at the moment is dimmed: the note menus with Send as CC, Seed without Repeatable.
    for (auto& b : noteBox) b.setAlpha (s.notesOff ? dimAlpha : 1.0f);
    seedBox.setAlpha (s.seedOff ? dimAlpha : 1.0f);

    // A saved project loaded while the window is open brings its zoom with it.
    if (zoomMenu.getSelectedId() != proc.getZoom() + 1)
    {
        zoomMenu.setSelectedId (proc.getZoom() + 1, juce::dontSendNotification);
        if (onZoomChosen) onZoomChosen (proc.getZoom());
    }
}

// ------------------------------------------------------------------------------------------------ fixed artwork

void DtPanel::paintBackdrop (juce::Graphics& g)
{
    g.setColour (panel());
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 12.0f);

    // Header
    textIn (g, "DICHOTOMY TREE", titleFont(), 340.0f, titleBaseline, goldText(), juce::Justification::centred);
    g.setColour (gold());
    g.fillRect (132.0f, 24.6f, ornamentLeftEnd - 132.0f, 0.8f);
    g.fillRect (ornamentRightStart, 24.6f, 546.0f - ornamentRightStart, 0.8f);
    g.fillEllipse (130.2f, 23.2f, 3.6f, 3.6f);
    g.fillEllipse (546.2f, 23.2f, 3.6f, 3.6f);

    // Section frames, each with a gap in its top line for the title
    for (const auto& f : frames())
    {
        g.setColour (gold());
        g.drawRoundedRectangle (f.x, f.y, f.w, f.h, 10.0f, 0.9f);
        const float tw = widthOf (f.title, font (11.0f, true, 2.2f));
        g.setColour (panel());
        g.fillRect (f.x + 12.0f, f.y - 5.0f, tw + 12.0f, 10.0f);
    }
    for (const auto& t : fixedTexts()) draw (g, t);

    // Each trigger goes to its gate's knob, and from there to A or B
    for (int i = 0; i < 2; ++i)
    {
        const float cx = gateX[i], lx = cx - kFork, rx = cx + kFork;
        line (g, { { cx, 106.0f }, { cx, 162.0f } });
        node (g, cx, 136.5f);
        line (g, { { cx, 268.0f }, { cx, 280.0f }, { lx, 280.0f }, { lx, 309.0f } });
        line (g, { { cx, 280.0f }, { rx, 280.0f }, { rx, 309.0f } });
        node (g, cx, 280.0f);

        juce::Path arc;      // the knob's range (7:30 round to 4:30) with a dot at each end
        arc.addCentredArc (cx, knobY, knobRing, knobRing, 0.0f, juce::degreesToRadians (-135.0f), juce::degreesToRadians (135.0f), true);
        g.setColour (gold());
        g.strokePath (arc, juce::PathStrokeType (0.9f));
        const float d = knobRing * 0.70710678f;
        g.fillEllipse (cx - d - 1.8f, knobY + d - 1.8f, 3.6f, 3.6f);
        g.fillEllipse (cx + d - 1.8f, knobY + d - 1.8f, 3.6f, 3.6f);
    }

    // The four outputs, to their notes and on to Send as
    for (int o = 0; o < 4; ++o)
    {
        line (g, { { kCol[o], 323.0f }, { kCol[o], 394.0f } });
        node (g, kCol[o], 364.5f);
        line (g, { { kCol[o], 416.0f }, { kCol[o], 444.0f } });
    }
    line (g, { { kCol[0], 444.0f }, { kCol[3], 444.0f } });
    node (g, kCol[1], 444.0f);
    node (g, kCol[2], 444.0f);
    line (g, { { 340.0f, 444.0f }, { 340.0f, 454.0f } });
    node (g, 340.0f, 444.0f);
    line (g, { { 445.0f, 465.5f }, { 480.0f, 465.5f } });
}

// ------------------------------------------------------------------------------------------------ live drawing

void DtPanel::paintOverChildren (juce::Graphics& g)
{
    // Only what lies in the area being redrawn is drawn (text is the expensive part).
    const auto clip = g.getClipBounds();
    const auto areas = liveAreas();

    for (int o = 0; o < 4; ++o)
        if (clip.intersects (areas[o]))
            drawLamp (g, kCol[o], kLampY, state.lamp[o], 5.0f);

    for (const auto& t : liveTexts())
        if (clip.toFloat().intersects (t.area())) draw (g, t);

    if (state.linked && clip.intersects (areas[6]))
    {
        const float a = gateX[0] + 73.0f, b = gateX[1] - 73.0f;
        line (g, { { a, 95.0f }, { b, 95.0f } });
        line (g, { { b - 9.0f, 91.0f }, { b - 2.0f, 95.0f }, { b - 9.0f, 99.0f } });
        node (g, a, 95.0f);
        node (g, b, 95.0f);
    }
    for (int i = 0; i < 2; ++i)
        if (state.cv[i] && clip.intersects (areas[7 + i]))
            dotted (g, { kCvX[i] - 39.0f, 195.0f }, { gateX[i] + 31.0f, 195.0f });
}

// ================================================================================================ editor

DichotomyAudioProcessorEditor::DichotomyAudioProcessorEditor (DichotomyAudioProcessor& p)
    : juce::AudioProcessorEditor (p), proc (p), panel (p)
{
    addAndMakeVisible (panel);
    panel.setBounds (0, 0, panelW, panelH);
    panel.onZoomChosen = [this] (int z) { applyZoom (z); };
    setResizable (false, false);
    applyZoom (proc.getZoom());
}

void DichotomyAudioProcessorEditor::applyZoom (int z)
{
    proc.setZoom (z);
    const float s = DichotomyAudioProcessor::kZooms[proc.getZoom()];
    setSize (juce::roundToInt ((float) panelW * s), juce::roundToInt ((float) panelH * s));
}

void DichotomyAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (window());
}

void DichotomyAudioProcessorEditor::resized()
{
    const float s = (float) getWidth() / (float) panelW;
    panel.setTransform (juce::AffineTransform::scale (s));
}
