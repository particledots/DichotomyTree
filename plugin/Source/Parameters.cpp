#include "Parameters.h"

namespace DtParams
{
using namespace dichotomy;

const GateIds gate[kNumGates] = {
    { "g1In", "g1Chance", "g1Toggle", "g1Latch", "g1NoteA", "g1NoteB", "g1Cv" },
    { "g2In", "g2Chance", "g2Toggle", "g2Latch", "g2NoteA", "g2NoteB", "g2Cv" } };

juce::String noteName (int n)
{
    static const char* const names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[n % 12]) + juce::String (n / 12 - 2);
}

namespace
{
    juce::StringArray withNotes (juce::StringArray a)
    {
        for (int n = 0; n < 128; ++n) a.add (noteName (n));
        return a;
    }
}

const juce::StringArray& input1Names() { static const auto a = withNotes ({ "Any note" }); return a; }
const juce::StringArray& input2Names() { static const auto a = withNotes ({ "Same as Gate 1", "Any note" }); return a; }
const juce::StringArray& outputNames() { static const auto a = withNotes ({ "Off", "As played" }); return a; }
const juce::StringArray& sendAsNames() { static const juce::StringArray a { "Note", "CC", "Both" }; return a; }

const juce::StringArray& cvNames()
{
    static const auto a = [] { juce::StringArray s { "Off" }; for (int c = 1; c <= kMaxCvCc; ++c) s.add ("CC " + juce::String (c)); return s; }();
    return a;
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const Settings d;

    auto choice = [&] (const char* id, const juce::String& name, const juce::StringArray& list, int def)
    { layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, list, def)); };
    auto flag = [&] (const char* id, const juce::String& name)
    { layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, false)); };

    for (int g = 0; g < kNumGates; ++g)
    {
        const GateIds& i = gate[g];
        const juce::String n = "Gate " + juce::String (g + 1) + " ";
        choice (i.in, n + "Trigger", g == 0 ? input1Names() : input2Names(), 0);
        layout.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { i.chance, 1 }, n + "Chance of B", 0, 100, d.gate[g].chance,
            juce::AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return juce::String (v) + "%"; })
                                               .withValueFromStringFunction ([] (const juce::String& s) { return s.getIntValue(); })));
        flag (i.toggle, n + "Toggle");
        flag (i.latch,  n + "Latch");
        choice (i.noteA, n + "A Note", outputNames(), d.gate[g].note[0] + 2);
        choice (i.noteB, n + "B Note", outputNames(), d.gate[g].note[1] + 2);
        choice (i.cv,    n + "CV from CC", cvNames(), 0);
    }
    choice (sendAs, "Send as", sendAsNames(), 0);
    layout.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { outChannel, 1 }, "MIDI Out Channel", 1, 16, kDefaultChannel));
    flag (repeatable, "Repeatable");
    layout.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { seed, 1 }, "Seed", 1, 99, 1));
    return layout;
}

Settings read (const juce::AudioProcessorValueTreeState& a)
{
    auto v = [&] (const char* id) { return juce::roundToInt (a.getRawParameterValue (id)->load()); };
    Settings s;
    const int in1 = v (gate[0].in), in2 = v (gate[1].in);
    s.input1 = in1 == 0 ? kInputAny : in1 - 1;
    s.input2 = in2 == 0 ? kInputSame : (in2 == 1 ? kInputAny : in2 - 2);
    for (int g = 0; g < kNumGates; ++g)
    {
        GateSettings& out = s.gate[g];
        out.chance = v (gate[g].chance);
        out.toggle = v (gate[g].toggle) != 0;
        out.latch  = v (gate[g].latch) != 0;
        const char* const ids[2] = { gate[g].noteA, gate[g].noteB };
        for (int side = 0; side < 2; ++side)
        {
            const int i = v (ids[side]);
            out.note[side] = i == 0 ? kNoteOff : (i == 1 ? kNoteAsPlayed : i - 2);
        }
        out.cvCc = v (gate[g].cv);
    }
    s.sendAs = v (sendAs);
    s.channel = v (outChannel);
    s.repeatable = v (repeatable) != 0;
    s.seed = v (seed);
    return s;
}
}
