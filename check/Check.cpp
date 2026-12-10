// DichotomyCheck: runs the plugin layer without a host. The build workflow runs it on every push and fails if any
// check fails.
//
//   1. The control list is exactly what each shipped version had (ids, order, ranges, defaults, menu lists): golden
//      files layout-<version>.txt.
//   2. Projects saved by each shipped version (golden saved states, every control away from its default) load unchanged.
//   3. It is a MIDI effect: no audio buses, MIDI in and out, no latency, no tail.
//   4. The MIDI path: channel, velocity and sample position kept, everything else passed on unchanged and in order,
//      note-offs from the record, CV from CC, Repeatable against a play head.
//   5. Automation: moving every control through every value starts no note, with and without held keys.
//   6. Transport stop, reset / releaseResources / prepareToPlay, All Notes Off and bypass while notes are sounding all
//      end with every sent note switched off.
//   7. Stuck-note fuzz through the real plugin. After every key is released and Latch is off, nothing sounds.
//   8. The panel: opens at its design size; the title stays between its ornaments at five zoom sizes (in the drawn
//      pixels); every text and menu entry fits and none touches another; no controls overlap; every menu entry can be
//      chosen; the fixed artwork is a stored picture, the live areas cover everything that changes, and the live update
//      is much lighter than drawing the whole panel. --snapshot <folder> writes pictures of it.

#include "PluginEditor.h"
#include "Controls.h"
#include "PluginProcessor.h"
#include "Parameters.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include <vector>

static int checks = 0, failures = 0;

#define CHECK(cond, ...)                                                   \
    do {                                                                   \
        ++checks;                                                          \
        if (! (cond)) {                                                    \
            if (++failures < 40) {                                         \
                std::printf ("FAIL line %d: %s   ", __LINE__, #cond);      \
                std::printf (__VA_ARGS__);                                 \
                std::printf ("\n");                                        \
            }                                                              \
        }                                                                  \
    } while (0)

using Proc = DichotomyAudioProcessor;
using Param = juce::RangedAudioParameter;

static std::vector<Param*> allParams (Proc& proc)
{
    std::vector<Param*> v;
    for (auto* base : proc.getParameters())
        if (auto* p = dynamic_cast<Param*> (base)) v.push_back (p);
    return v;
}
static Param* param (Proc& proc, const char* id) { return proc.getValueTreeState().getParameter (id); }
static int steps (Param* p)
{
    const auto& r = p->getNormalisableRange();
    return juce::roundToInt ((r.end - r.start) / juce::jmax (1.0f, r.interval)) + 1;
}
static void setIndex (Param* p, int i) { p->setValueNotifyingHost (p->convertTo0to1 (p->getNormalisableRange().start + (float) i)); }
static int getIndex (Param* p) { return juce::roundToInt (p->convertFrom0to1 (p->getValue()) - p->getNormalisableRange().start); }
static void set (Proc& proc, const char* id, int i) { setIndex (param (proc, id), i); }
static const DtParams::GateIds& G (int g) { return DtParams::gate[g]; }

// A play head we can start, stop, move and loop.
struct FakePlayHead final : juce::AudioPlayHead
{
    bool playing = false, looping = false;
    double ppq = 0.0, bpm = 120.0, loopStart = 0.0, loopEnd = 4.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (playing);
        info.setPpqPosition (ppq);
        info.setBpm (bpm);
        info.setIsLooping (looping);
        info.setLoopPoints (juce::AudioPlayHead::LoopPoints { loopStart, loopEnd });
        return info;
    }
};

struct Out { int pos; juce::MidiMessage m; };

static std::vector<Out> run (Proc& proc, juce::MidiBuffer midi, int numSamples = 64, bool bypassed = false)
{
    juce::AudioBuffer<float> audio (0, numSamples);
    if (bypassed) proc.processBlockBypassed (audio, midi);
    else          proc.processBlock (audio, midi);
    std::vector<Out> v;
    for (const auto meta : midi) v.push_back ({ meta.samplePosition, meta.getMessage() });
    return v;
}

// "+36 -36 cc75=127 cc1=5"
static juce::String str (const std::vector<Out>& v)
{
    juce::StringArray s;
    for (auto& o : v)
    {
        if (o.m.isNoteOn())          s.add ("+" + juce::String (o.m.getNoteNumber()));
        else if (o.m.isNoteOff())    s.add ("-" + juce::String (o.m.getNoteNumber()));
        else if (o.m.isController()) s.add ("cc" + juce::String (o.m.getControllerNumber()) + "=" + juce::String (o.m.getControllerValue()));
        else                         s.add ("other");
    }
    return s.joinIntoString (" ");
}

static juce::MidiBuffer buf (const juce::MidiMessage& m, int at = 0) { juce::MidiBuffer b; b.addEvent (m, at); return b; }
static juce::MidiMessage onMsg (int note, int vel = 100, int ch = 1) { return juce::MidiMessage::noteOn (ch, note, (juce::uint8) vel); }
static juce::MidiMessage offMsg (int note, int ch = 1) { return juce::MidiMessage::noteOff (ch, note); }

static void prepare (Proc& proc)
{
    proc.setRateAndBufferSizeDetails (48000.0, 512);
    proc.prepareToPlay (48000.0, 512);
    run (proc, {}, 512);
}

// Chance 0 on gate 1 and 100 on gate 2: gate 1 always A (36), gate 2 always B (46).
static void certain (Proc& proc) { set (proc, G (0).chance, 0); set (proc, G (1).chance, 100); }

// Keeps what an instrument would be doing with the plugin's output.
struct Instrument
{
    int note[16][128] = {};
    bool cc[16][128] = {};
    int errors = 0, noteOns = 0;
    void take (const std::vector<Out>& v)
    {
        for (auto& o : v)
        {
            const int ch = o.m.getChannel() - 1;
            if (o.m.isNoteOn())  { if (note[ch][o.m.getNoteNumber()]++ != 0) ++errors; ++noteOns; }
            if (o.m.isNoteOff()) { if (note[ch][o.m.getNoteNumber()]-- != 1) ++errors; }
            if (o.m.isController() && o.m.getControllerNumber() >= 75 && o.m.getControllerNumber() <= 78)
                cc[ch][o.m.getControllerNumber()] = o.m.getControllerValue() > 0;
        }
    }
    int sounding() const { int n = 0; for (auto& c : note) for (int v : c) n += v != 0 ? 1 : 0; return n; }
    int high() const { int n = 0; for (auto& c : cc) for (bool v : c) n += v ? 1 : 0; return n; }
};

// ------------------------------------------------------------------------------------------------ 1. control list

static const char* const kVersions[] = { "0.1.0" };      // every version that shipped a golden list and state
static const int kControlsIn[] = { 18 };

static juce::StringArray dumpLayout (Proc& proc)
{
    juce::StringArray lines;
    int i = 0;
    for (auto* p : allParams (proc))
    {
        const auto& r = p->getNormalisableRange();
        juce::String line;
        line << i++ << " " << p->paramID << " v" << p->getVersionHint() << " | " << p->getName (100)
             << " | range " << juce::String (r.start, 4) << ".." << juce::String (r.end, 4) << " step " << juce::String (r.interval, 4)
             << " | default " << juce::String (p->convertFrom0to1 (p->getDefaultValue()), 4);
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (p)) line << " | choices " << c->choices.joinIntoString (";");
        if (dynamic_cast<juce::AudioParameterBool*> (p) != nullptr) line << " | switch";
        lines.add (line);
    }
    return lines;
}

// The value every control gets in a golden project: away from its default.
static int goldenIndex (Param* p, int i)
{
    const int n = steps (p), def = juce::roundToInt (p->convertFrom0to1 (p->getDefaultValue()) - p->getNormalisableRange().start);
    int v = (i * 7 + 3) % n;
    if (v == def) v = (v + 1) % n;
    return v;
}

static void writeGoldenFiles (const juce::File& dir)
{   // writes the golden files of THIS version only, and never overwrites a version that already shipped
    Proc proc;
    const juce::String version (JucePlugin_VersionString);
    const juce::File layout = dir.getChildFile ("layout-" + version + ".txt");
    const juce::File state  = dir.getChildFile ("state-" + version + ".xml");
    if (layout.existsAsFile() || state.existsAsFile()) { std::printf ("golden files for %s already exist: not touched\n", version.toRawUTF8()); return; }
    layout.replaceWithText (dumpLayout (proc).joinIntoString ("\n") + "\n", false, false, "\n");
    auto params = allParams (proc);
    for (int i = 0; i < (int) params.size(); ++i) setIndex (params[(size_t) i], goldenIndex (params[(size_t) i], i));
    proc.setZoom (3);
    juce::MemoryBlock mb;
    proc.getStateInformation (mb);
    state.replaceWithText (juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize())->toString(), false, false, "\n");
    std::printf ("wrote %s and %s\n", layout.getFullPathName().toRawUTF8(), state.getFullPathName().toRawUTF8());
}

static void testControlList (const juce::File& dir)
{
    Proc proc;
    const auto now = dumpLayout (proc);
    for (size_t k = 0; k < std::size (kVersions); ++k)
    {
        juce::StringArray old;
        old.addLines (dir.getChildFile (juce::String ("layout-") + kVersions[k] + ".txt").loadFileAsString());
        old.removeEmptyStrings();
        CHECK (old.size() == kControlsIn[k], "reference list %s has %d controls", kVersions[k], old.size());
        CHECK (now.size() >= old.size(), "control count %d is smaller than %s's %d", now.size(), kVersions[k], old.size());
        int same = 0;
        for (int i = 0; i < old.size() && i < now.size(); ++i)
        {
            if (old[i] == now[i]) ++same;
            else std::printf ("control %d differs from %s:\n   shipped: %s\n   now:     %s\n", i, kVersions[k], old[i].toRawUTF8(), now[i].toRawUTF8());
        }
        CHECK (same == old.size(), "%d of %d controls identical to %s", same, old.size(), kVersions[k]);
        std::printf ("control list: %d controls, first %d identical to %s\n", now.size(), same, kVersions[k]);
    }
}

// ------------------------------------------------------------------------------------------------ 2. old projects

static void testOldProjects (const juce::File& dir)
{
    for (size_t k = 0; k < std::size (kVersions); ++k)
    {
        const char* version = kVersions[k];
        const auto xml = juce::parseXML (dir.getChildFile (juce::String ("state-") + version + ".xml"));
        CHECK (xml != nullptr, "golden state %s readable", version);
        if (xml == nullptr) continue;
        CHECK (xml->getStringAttribute ("pluginVersion") == version, "golden state is from %s", version);
        juce::MemoryBlock mb;
        juce::AudioProcessor::copyXmlToBinary (*xml, mb);
        Proc proc;
        proc.setStateInformation (mb.getData(), (int) mb.getSize());
        auto params = allParams (proc);
        int same = 0;
        for (int i = 0; i < (int) params.size() && i < kControlsIn[k]; ++i)
            same += getIndex (params[(size_t) i]) == goldenIndex (params[(size_t) i], i) ? 1 : 0;
        CHECK (same == kControlsIn[k], "project saved by %s: %d of %d controls restored", version, same, kControlsIn[k]);
        CHECK (proc.getZoom() == 3, "zoom restored (%d)", proc.getZoom());
        for (int i = kControlsIn[k]; i < (int) params.size(); ++i)
            CHECK (juce::approximatelyEqual (params[(size_t) i]->getValue(), params[(size_t) i]->getDefaultValue()), "later control at its default");
        juce::MemoryBlock again;
        proc.getStateInformation (again);
        Proc proc2;
        proc2.setStateInformation (again.getData(), (int) again.getSize());
        auto p2 = allParams (proc2);
        int same2 = 0;
        for (int i = 0; i < (int) params.size(); ++i) same2 += getIndex (p2[(size_t) i]) == getIndex (params[(size_t) i]) ? 1 : 0;
        CHECK (same2 == (int) params.size() && proc2.getZoom() == 3, "save and reopen: %d of %d", same2, (int) params.size());
        std::printf ("old projects: %s restored (%d controls)\n", version, same);
    }
    Proc proc;
    const char junk[] = "not a saved state";
    proc.setStateInformation (junk, (int) sizeof (junk));
    for (auto* p : allParams (proc)) CHECK (juce::approximatelyEqual (p->getValue(), p->getDefaultValue()), "junk state ignored (%s)", p->paramID.toRawUTF8());
}

// ------------------------------------------------------------------------------------------------ 3. flags

static void testFlags()
{
    Proc proc;
    CHECK (proc.isMidiEffect() && proc.acceptsMidi() && proc.producesMidi(), "MIDI effect, MIDI in and out");
    CHECK (proc.getBusCount (true) == 0 && proc.getBusCount (false) == 0, "no audio buses");
    CHECK (proc.getLatencySamples() == 0 && proc.getTailLengthSeconds() <= 0.0, "no latency, no tail");
    CHECK (proc.getName() == "Dichotomy Tree", "name");
    CHECK (allParams (proc).size() == 18, "18 controls (%d)", (int) allParams (proc).size());
    const auto s = DtParams::read (proc.getValueTreeState());
    const dichotomy::Settings d;
    CHECK (s.input1 == d.input1 && s.input2 == d.input2 && s.sendAs == d.sendAs && s.channel == 11 && ! s.repeatable && s.seed == 1, "default settings");
    for (int g = 0; g < 2; ++g)
        CHECK (s.gate[g].chance == 50 && ! s.gate[g].toggle && ! s.gate[g].latch && s.gate[g].cvCc == 0
               && s.gate[g].note[0] == d.gate[g].note[0] && s.gate[g].note[1] == d.gate[g].note[1], "default gate %d", g + 1);
    CHECK (DtParams::noteName (60) == "C3" && DtParams::noteName (36) == "C1" && DtParams::noteName (46) == "A#1", "Logic's note names");
}

// ------------------------------------------------------------------------------------------------ 4. MIDI path

static void testMidiPath()
{
    {   // everything else passes, in order, around the notes
        Proc proc; prepare (proc); certain (proc);
        juce::MidiBuffer in;
        in.addEvent (juce::MidiMessage::controllerEvent (3, 1, 64), 10);
        in.addEvent (juce::MidiMessage::pitchWheel (3, 9000), 20);
        in.addEvent (juce::MidiMessage::channelPressureChange (3, 50), 30);
        in.addEvent (juce::MidiMessage::programChange (3, 7), 40);
        in.addEvent (onMsg (60, 90, 3), 100);
        in.addEvent (juce::MidiMessage::controllerEvent (3, 64, 127), 100);
        const auto out = run (proc, in, 512);
        CHECK (out.size() == 7, "4 passed on + 2 notes + pedal: %s", str (out).toRawUTF8());
        if (out.size() == 7)
        {
            CHECK (out[0].m.isController() && out[0].pos == 10 && out[0].m.getChannel() == 3, "CC passes");
            CHECK (out[1].m.isPitchWheel() && out[2].m.isChannelPressure() && out[3].m.isProgramChange(), "others pass");
            CHECK (out[4].m.isNoteOn() && out[4].m.getNoteNumber() == 36 && out[4].m.getChannel() == 11 && out[4].m.getVelocity() == 90 && out[4].pos == 100, "gate 1 A");
            CHECK (out[5].m.isNoteOn() && out[5].m.getNoteNumber() == 46 && out[5].pos == 100, "gate 2 B");
            CHECK (out[6].m.isController() && out[6].m.getControllerNumber() == 64, "pedal after the notes, as it came in");
        }
        CHECK (str (run (proc, buf (offMsg (60, 3), 17))) == "-36 -46", "release");
        CHECK (str (run (proc, buf (offMsg (61, 3)))) == "-61", "an unknown release passes on");
        CHECK (str (run (proc, buf (juce::MidiMessage (0x92, 60, 80)))) == "+36 +46", "trigger");
        CHECK (str (run (proc, buf (juce::MidiMessage (0x92, 60, 0)))) == "-36 -46", "velocity 0 is a release");
    }
    {   // a note that is not a trigger passes through
        Proc proc; prepare (proc); certain (proc);
        set (proc, G (0).in, 1 + 36);
        CHECK (str (run (proc, buf (onMsg (40)))) == "+40" && str (run (proc, buf (offMsg (40)))) == "-40", "not a trigger: through");
        CHECK (str (run (proc, buf (onMsg (36)))) == "+36 +46", "the chosen note triggers");
        CHECK (str (run (proc, buf (offMsg (36)))) == "-36 -46", "and releases");
        set (proc, G (1).in, 2 + 38);
        CHECK (str (run (proc, buf (onMsg (38)))) == "+46", "gate 2's own trigger");
        run (proc, buf (offMsg (38)));
    }
    {   // CV from CC
        Proc proc; prepare (proc); certain (proc);
        const auto cc = juce::MidiMessage::controllerEvent (1, 1, 127);
        CHECK (str (run (proc, buf (cc))) == "cc1=127", "CV off: the CC passes");
        set (proc, G (0).cv, 1);
        CHECK (str (run (proc, buf (cc))) == "", "CV on: the CC is used up");
        CHECK (str (run (proc, buf (onMsg (60)))) == "+38 +46", "CV 127 turns 0 %% into 100 %%");
        run (proc, buf (offMsg (60)));
        CHECK (std::abs (proc.getDisplay().cv[0].load() - 1.0f) < 0.001f, "the panel sees the CV");
        CHECK (str (run (proc, buf (juce::MidiMessage::controllerEvent (1, 2, 5)))) == "cc2=5", "other CCs still pass");
    }
    {   // Send as CC and Both, poly aftertouch
        Proc proc; prepare (proc); certain (proc);
        set (proc, DtParams::sendAs, 1);
        CHECK (str (run (proc, buf (onMsg (60)))) == "cc75=127 cc78=127", "CC");
        CHECK (str (run (proc, buf (offMsg (60)))) == "cc75=0 cc78=0", "CC off");
        set (proc, DtParams::sendAs, 2);
        CHECK (str (run (proc, buf (onMsg (60)))) == "+36 cc75=127 +46 cc78=127", "Both");
        const auto at = run (proc, buf (juce::MidiMessage::aftertouchChange (1, 60, 44)));
        CHECK (at.size() == 2 && at[0].m.isAftertouch() && at[0].m.getNoteNumber() == 36 && at[1].m.getNoteNumber() == 46, "poly aftertouch follows");
        run (proc, buf (offMsg (60)));
    }
    {   // Repeatable: the same song gives the same result, also at another block size and through Cycle
        auto play = [] (int block, int seed, bool cycle)
        {
            Proc proc; FakePlayHead head;
            proc.setPlayHead (&head);
            prepare (proc);
            set (proc, DtParams::repeatable, 1);
            set (proc, DtParams::seed, seed - 1);
            head.playing = true; head.looping = cycle;
            juce::String result;
            const double inc = head.bpm / (60.0 * 48000.0);
            const long long step = 6000, total = step * 128;     // a trigger every 16th
            for (long long pos = 0; pos < total;)
            {
                const int n = (int) juce::jmin ((long long) block, total - pos);
                const double abs = (double) pos * inc;
                head.ppq = cycle ? std::fmod (abs, 4.0) : abs;
                juce::MidiBuffer in;
                for (long long t = (pos + step - 1) / step * step; t < pos + n; t += step)
                {
                    in.addEvent (onMsg (60), (int) (t - pos));
                    in.addEvent (offMsg (60), (int) (t - pos));
                }
                for (auto& o : run (proc, in, n))
                    if (o.m.isNoteOn()) result << o.m.getNoteNumber() << " ";
                pos += n;
            }
            proc.setPlayHead (nullptr);
            return result;
        };
        const auto a = play (512, 1, false);
        CHECK (a.length() > 700, "played (%d)", a.length());
        CHECK (a == play (64, 1, false) && a == play (1024, 1, false), "same result at any block size");
        CHECK (a != play (512, 2, false), "another seed, another result");
        const auto c = play (512, 1, true);
        const int lap = c.length() / 8;
        CHECK (c.length() % 8 == 0 && c.substring (0, lap) == c.substring (lap, 2 * lap) && c.substring (0, lap) == c.substring (7 * lap), "each Cycle lap repeats");
    }
}

// ------------------------------------------------------------------------------------------------ 5. automation

static void testAutomation()
{
    for (int held = 0; held < 2; ++held)
    {
        Proc proc; prepare (proc);
        if (held) run (proc, buf (onMsg (60)));
        int noteOns = 0, messages = 0;
        for (auto* p : allParams (proc))
        {
            const int n = steps (p);
            for (int i = 0; i < n; ++i)
            {
                setIndex (p, i);
                for (auto& o : run (proc, {})) { ++messages; noteOns += o.m.isNoteOn() ? 1 : 0; }
            }
            p->setValueNotifyingHost (p->getDefaultValue());
            for (auto& o : run (proc, {})) { ++messages; noteOns += o.m.isNoteOn() ? 1 : 0; }
        }
        CHECK (noteOns == 0, "automation (held %d) started %d notes", held, noteOns);
        if (! held) CHECK (messages == 0, "automation with nothing held sends nothing (%d)", messages);
        if (held) { run (proc, buf (offMsg (60))); }
    }
}

// ------------------------------------------------------------------------------------------------ 6. stops

static void testStops()
{
    auto start = [] (Proc& proc, Instrument& inst)
    {
        prepare (proc); certain (proc);
        set (proc, G (1).latch, 1);
        set (proc, DtParams::sendAs, 2);
        run (proc, {});
        inst.take (run (proc, buf (onMsg (60))));
        CHECK (inst.sounding() == 2 && inst.high() == 2, "two notes sounding");
    };
    auto clean = [] (Instrument& inst, const char* what)
    {
        CHECK (inst.sounding() == 0 && inst.high() == 0 && inst.errors == 0, "%s: %d sounding, %d CC high, %d errors", what, inst.sounding(), inst.high(), inst.errors);
    };
    {
        Proc proc; Instrument inst; FakePlayHead head; head.playing = true; proc.setPlayHead (&head);
        start (proc, inst);
        head.playing = false;
        inst.take (run (proc, {})); clean (inst, "transport stop");
        CHECK (str (run (proc, buf (offMsg (60)))) == "", "no stray note-off after a stop");
        proc.setPlayHead (nullptr);
    }
    for (int how = 0; how < 3; ++how)
    {
        Proc proc; Instrument inst;
        start (proc, inst);
        if (how == 0) proc.reset();
        if (how == 1) proc.releaseResources();
        if (how == 2) proc.prepareToPlay (44100.0, 256);
        inst.take (run (proc, {})); clean (inst, "reset / release / prepare");
        CHECK (str (run (proc, buf (offMsg (60)))) == "", "no stray note-off after a reset");
    }
    {
        Proc proc; Instrument inst;
        start (proc, inst);
        const auto out = run (proc, buf (juce::MidiMessage::allNotesOff (1)));
        inst.take (out); clean (inst, "All Notes Off");
        CHECK (out.size() > 0 && out.back().m.isAllNotesOff(), "and it passes on");
    }
    {
        Proc proc; Instrument inst;
        start (proc, inst);
        inst.take (run (proc, {}, 64, true));              // bypass: the latched note ends, the held one stays
        CHECK (inst.sounding() == 1, "bypass releases the latch only (%d)", inst.sounding());
        inst.take (run (proc, buf (offMsg (60)), 64, true)); clean (inst, "release while bypassed");
        CHECK (str (run (proc, buf (onMsg (62)), 64, true)) == "+62", "bypassed: notes pass through");
        CHECK (str (run (proc, buf (offMsg (62)))) == "-62", "and their release too, after bypass");
    }
}

// ------------------------------------------------------------------------------------------------ 7. fuzz

static void fuzz (bool withBypass, uint32_t seed)
{
    std::mt19937 rng (seed);
    auto pick = [&] (int n) { return (int) (rng() % (unsigned) n); };
    Proc proc; FakePlayHead head; proc.setPlayHead (&head); prepare (proc);
    auto params = allParams (proc);
    Instrument inst;
    bool down[2][128] = {};
    long blocks = 0;
    const int sizes[] = { 0, 1, 16, 64, 480, 4096 };
    for (int round = 0; round < 30; ++round)
    {
        for (int b = 0; b < 800; ++b)
        {
            const int n = sizes[pick (6)];
            juce::MidiBuffer in;
            int at = 0;
            for (int k = pick (5); k > 0; --k)
            {
                const int ch = pick (2), note = 34 + pick (14), what = pick (20);
                if (n > 0) at = juce::jmin (n - 1, at + pick (n / 4 + 1));
                if (what < 17)
                {   // press a key that is up, let go of one that is down (as a keyboard does)
                    if (down[ch][note]) in.addEvent (offMsg (note, ch + 1), at);
                    else                in.addEvent (onMsg (note, 1 + pick (127), ch + 1), at);
                    down[ch][note] = ! down[ch][note];
                }
                else if (what < 19) in.addEvent (juce::MidiMessage::controllerEvent (ch + 1, 1 + pick (2), pick (128)), at);
                else if (pick (10) == 0) in.addEvent (juce::MidiMessage::allNotesOff (ch + 1), at);
            }
            if (pick (3) == 0)
            {
                auto* p = params[(size_t) pick ((int) params.size())];
                setIndex (p, pick (steps (p)));
            }
            // channels 1 and 2 are the player's: keep the plugin's output off them, so the two can be told apart
            if (getIndex (param (proc, DtParams::outChannel)) < 2) set (proc, DtParams::outChannel, 10);
            if (pick (3) == 0) set (proc, G (pick (2)).in, 0);
            if (pick (60) == 0) head.playing = ! head.playing;
            head.ppq = pick (64) * 0.25;
            if (pick (300) == 0) proc.reset();
            inst.take (run (proc, in, n, withBypass && pick (4) == 0));
            ++blocks;
        }
        juce::MidiBuffer in;
        for (int ch = 0; ch < 2; ++ch)
            for (int k = 0; k < 128; ++k)
                if (down[ch][k]) { in.addEvent (offMsg (k, ch + 1), 0); down[ch][k] = false; }
        set (proc, G (0).latch, 0); set (proc, G (1).latch, 0);
        inst.take (run (proc, in));
        CHECK (inst.sounding() == 0 && inst.high() == 0, "round %d: %d notes and %d CC left after every key was released", round, inst.sounding(), inst.high());
    }
    CHECK (inst.errors == 0, "%d doubled or stray notes", inst.errors);
    std::printf ("stuck-note fuzz through the plugin%s: %ld blocks, %d note-ons, %d errors, %d left sounding\n",
                 withBypass ? " (with bypass)" : "", blocks, inst.noteOns, inst.errors, inst.sounding());
    proc.setPlayHead (nullptr);
}

// ------------------------------------------------------------------------------------------------ 8. panel

static std::unique_ptr<juce::AudioProcessorEditor> open (Proc& proc)
{
    return std::unique_ptr<juce::AudioProcessorEditor> (proc.createEditorAndMakeActive());
}
static void close (Proc& proc, std::unique_ptr<juce::AudioProcessorEditor>& e)
{
    proc.editorBeingDeleted (e.get());
    e.reset();
}
static DtPanel& panelOf (juce::AudioProcessorEditor& e) { return dynamic_cast<DichotomyAudioProcessorEditor&> (e).getPanel(); }

// No two texts touch, no text lies on a control or across a frame line, no two controls overlap.
static void checkLayout (Proc& proc, const char* state)
{
    auto e = open (proc);
    DtPanel& panel = panelOf (*e);
    panel.refresh();
    std::vector<DtPanel::Text> texts = DtPanel::fixedTexts();
    for (auto& t : panel.liveTexts()) texts.push_back (t);
    const float tw = DtStyle::titleWidth();
    const juce::Rectangle<float> title (340.0f - tw * 0.5f, DtStyle::titleBaseline - 19.0f, tw, 21.0f);

    int bad = 0;
    auto report = [&] (const juce::String& what) { if (++bad < 12) std::printf ("  [%s] %s\n", state, what.toRawUTF8()); };

    struct Box { juce::String name; juce::Rectangle<float> r; bool round; };
    std::vector<Box> controls;
    for (auto* c : panel.getChildren())
    {
        if (c == &panel.getBackdrop()) continue;
        const bool isKnob = dynamic_cast<juce::Slider*> (c) != nullptr;
        controls.push_back ({ c->getName(), c->getBounds().toFloat(), isKnob });
    }
    CHECK (controls.size() == 19, "19 controls on the panel (18 and Zoom): %d", (int) controls.size());
    auto hits = [] (const Box& b, juce::Rectangle<float> r)
    {
        if (! b.round) return b.r.intersects (r);
        const auto c = b.r.getCentre();                      // a knob and its ring are round
        return c.getDistanceFrom (r.getConstrainedPoint (c)) < DtPanel::knobRing + 1.0f;
    };
    for (size_t i = 0; i < texts.size(); ++i)
    {
        const auto r = texts[i].area();
        if (! juce::Rectangle<float> (4.0f, 4.0f, DtPanel::W - 8.0f, DtPanel::H - 8.0f).contains (r)) report ("off the panel: " + texts[i].text);
        if (r.intersects (title)) report ("on the title: " + texts[i].text);
        for (size_t j = i + 1; j < texts.size(); ++j)
            if (r.expanded (1.0f).intersects (texts[j].area())) report ("texts touch: " + texts[i].text + " / " + texts[j].text);
        for (const auto& c : controls)
            if (hits (c, r)) report ("text on a control: " + texts[i].text + " / " + c.name);
        bool isTitle = false;
        for (const auto& f : DtPanel::frames()) isTitle = isTitle || texts[i].text == f.title;
        if (! isTitle)
            for (const auto& f : DtPanel::frames())
            {
                const juce::Rectangle<float> box (f.x, f.y, f.w, f.h);
                if (box.intersects (r) && ! box.reduced (3.0f).contains (r)) report ("text across a frame line: " + texts[i].text + " / " + f.title);
            }
    }
    for (size_t i = 0; i < controls.size(); ++i)
    {
        if (title.intersects (controls[i].r)) report ("control on the title: " + controls[i].name);
        for (size_t j = i + 1; j < controls.size(); ++j)
        {
            const bool overlap = controls[i].round ? hits (controls[i], controls[j].r) : hits (controls[j], controls[i].r);
            if (overlap) report ("controls overlap: " + controls[i].name + " / " + controls[j].name);
        }
        bool inside = controls[i].name == "Zoom";
        for (const auto& f : DtPanel::frames())
            inside = inside || juce::Rectangle<float> (f.x, f.y, f.w, f.h).reduced (2.0f).contains (controls[i].r);
        if (! inside) report ("control outside the frames: " + controls[i].name);
    }
    CHECK (bad == 0, "layout (%s): %d problems", state, bad);
    close (proc, e);
}

static void setState (Proc& proc, int which)
{
    if (which == 1)       // everything on, longest texts
    {
        set (proc, G (0).in, 1 + 22); set (proc, G (1).in, 2 + 126);
        for (int g = 0; g < 2; ++g)
        {
            set (proc, G (g).toggle, 1); set (proc, G (g).latch, 1); set (proc, G (g).cv, 119); set (proc, G (g).chance, 100);
            set (proc, G (g).noteA, 1); set (proc, G (g).noteB, 2 + 10);
        }
        set (proc, DtParams::sendAs, 2); set (proc, DtParams::outChannel, 15);
        set (proc, DtParams::repeatable, 1); set (proc, DtParams::seed, 98);
    }
    if (which == 2)       // Send as CC, CV, gate 2 with its own trigger
    {
        set (proc, G (1).in, 1);
        set (proc, G (0).cv, 1);
        set (proc, DtParams::sendAs, 1);
        set (proc, G (0).chance, 75); set (proc, G (1).chance, 5);
    }
}

static int litPixels (const juce::Image& img, int x0, int x1, int y0, int y1)
{
    int n = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
            if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++n;
    return n;
}

static void testPanel()
{
    using namespace DtStyle;
    {
        Proc proc; prepare (proc);
        auto e = open (proc);
        CHECK (e != nullptr && e->getWidth() == DtPanel::W && e->getHeight() == DtPanel::H, "design size %dx%d", e->getWidth(), e->getHeight());
        close (proc, e);
    }

    // The title fits between its ornaments, measured with the panel's own font and in the drawn pixels at every zoom
    const float tw = titleWidth();
    CHECK (tw > 100.0f && tw <= titleRight - titleLeft, "title width %.1f fits %.0f", tw, titleRight - titleLeft);
    std::printf ("title \"DICHOTOMY TREE\": %.1f of %.0f panel units\n", tw, titleRight - titleLeft);
    for (int z = 0; z < Proc::kNumZooms; ++z)
    {
        Proc proc; prepare (proc);
        auto e = open (proc);
        panelOf (*e).getZoomMenu().setSelectedId (z + 1, juce::sendNotificationSync);
        const float s = Proc::kZooms[z];
        CHECK (e->getWidth() == juce::roundToInt (DtPanel::W * s) && e->getHeight() == juce::roundToInt (DtPanel::H * s) && proc.getZoom() == z,
               "the Zoom menu sets %.0f%% (%dx%d)", s * 100.0f, e->getWidth(), e->getHeight());
        const auto img = e->createComponentSnapshot (e->getLocalBounds(), true, 1.0f);
        const float sx = (float) e->getWidth() / (float) DtPanel::W;
        const int y0 = (int) (10 * sx), y1 = (int) (40 * sx);
        const int inside = litPixels (img, (int) std::ceil (titleLeft * sx), (int) (titleRight * sx), y0, y1);
        const int spill = litPixels (img, (int) std::ceil ((ornamentLeftEnd + 1.5f) * sx), (int) ((titleLeft - 0.5f) * sx), y0, y1)
                        + litPixels (img, (int) std::ceil ((titleRight + 0.5f) * sx), (int) ((ornamentRightStart - 1.5f) * sx), y0, y1);
        CHECK (inside > 60 && spill == 0, "size %.0f%%: title inside its room (%d lit inside, %d outside)", s * 100.0f, inside, spill);
        close (proc, e);
    }
    {   // zoom is restored into an open window
        Proc proc; prepare (proc);
        juce::MemoryBlock mb;
        proc.setZoom (4); proc.getStateInformation (mb); proc.setZoom (1);
        auto e = open (proc);
        proc.setStateInformation (mb.getData(), (int) mb.getSize());
        panelOf (*e).refresh();
        CHECK (e->getWidth() == DtPanel::W * 2, "a loaded project brings its zoom (%d)", e->getWidth());
        close (proc, e);
    }

    // Layout, in three states
    const char* const stateName[3] = { "default", "everything on", "send CC" };
    for (int s = 0; s < 3; ++s)
    {
        Proc proc; prepare (proc);
        setState (proc, s);
        run (proc, {});
        checkLayout (proc, stateName[s]);
    }

    // Every menu entry fits, can be chosen, and shows what the control says
    {
        Proc proc; prepare (proc);
        auto e = open (proc);
        DtPanel& panel = panelOf (*e);
        int boxes = 0, wrong = 0, wide = 0, entries = 0;
        float widest = 0.0f;
        for (auto* c : panel.getChildren())
        {
            auto* box = dynamic_cast<juce::ComboBox*> (c);
            if (box == nullptr) continue;
            ++boxes;
            auto* p = box == &panel.getZoomMenu() ? nullptr : param (proc, box->getComponentID().toRawUTF8());
            const int n = p != nullptr ? steps (p) : Proc::kNumZooms;
            CHECK (box->getNumItems() == n, "%s: %d entries, %d values", box->getName().toRawUTF8(), box->getNumItems(), n);
            for (int i = 0; i < box->getNumItems(); ++i)
            {
                const float w = widthOf (box->getItemText (i).toUpperCase(), DtLookAndFeel::comboFont());
                widest = juce::jmax (widest, w);
                if (w > DtLookAndFeel::comboRoom (box->getWidth())) { if (++wide < 5) std::printf ("  too wide: %s\n", box->getItemText (i).toRawUTF8()); }
                if (p == nullptr) continue;
                setIndex (p, i);
                ++entries;
                if (box->getSelectedItemIndex() != i || box->getText() != p->getCurrentValueAsText()) ++wrong;
                p->setValueNotifyingHost (p->getDefaultValue());
                box->setSelectedItemIndex (i, juce::sendNotificationSync);     // and choosing it sets the control
                if (getIndex (p) != i) ++wrong;
                p->setValueNotifyingHost (p->getDefaultValue());
            }
        }
        CHECK (boxes == 11 && wrong == 0, "%d menus, %d entries wrong", boxes, wrong);
        CHECK (wide == 0, "%d menu entries too wide (widest %.0f)", wide, widest);
        std::printf ("menus: %d menus, %d entries chosen and shown correctly, widest %.0f units\n", boxes, entries, widest);
        // the switches' labels
        for (auto* c : panel.getChildren())
            if (auto* s = dynamic_cast<DtSwitch*> (c))
                for (const auto& l : s->getLabels())
                {
                    const float room = s->getKind() == DtSwitch::Kind::Option ? (float) s->getWidth() - DtSwitch::labelX - 1.0f
                                                                             : (float) s->getWidth() / (float) s->getLabels().size() - 16.0f;
                    CHECK (widthOf (l, DtSwitch::labelFont()) <= room, "switch label %s: %.0f of %.0f", l.toRawUTF8(), widthOf (l, DtSwitch::labelFont()), room);
                }
        close (proc, e);
    }

    // The lamps follow the triggers, also very short ones
    {
        Proc proc; prepare (proc); certain (proc);
        auto e = open (proc);
        DtPanel& panel = panelOf (*e);
        panel.refresh();
        CHECK (! panel.lampLit (0) && ! panel.lampLit (3), "dark");
        run (proc, buf (onMsg (60)));
        panel.refresh();
        CHECK (panel.lampLit (0) && ! panel.lampLit (1) && ! panel.lampLit (2) && panel.lampLit (3), "1A and 2B");
        run (proc, buf (offMsg (60)));
        for (int i = 0; i < 4; ++i) panel.refresh();
        CHECK (! panel.lampLit (0) && ! panel.lampLit (3), "dark again");
        juce::MidiBuffer both; both.addEvent (onMsg (60), 0); both.addEvent (offMsg (60), 1);
        run (proc, both);
        panel.refresh();
        CHECK (panel.lampLit (0) && panel.lampLit (3), "a very short trigger still blinks");
        close (proc, e);
    }

    // Everything that changes lies inside the areas that get redrawn
    {
        Proc proc; prepare (proc);
        auto e = open (proc);
        DtPanel& panel = panelOf (*e);
        panel.refresh();
        const auto before = e->createComponentSnapshot (e->getLocalBounds(), true, 1.0f);
        juce::RectangleList<int> may;
        for (const auto& a : DtPanel::liveAreas()) may.add (a);
        for (auto* c : panel.getChildren()) if (c != &panel.getBackdrop()) may.add (c->getBounds());
        for (int s = 1; s <= 2; ++s)
        {
            setState (proc, s);
            run (proc, buf (onMsg (22)));
            panel.refresh();
            const auto after = e->createComponentSnapshot (e->getLocalBounds(), true, 1.0f);
            int stray = 0;
            for (int y = 0; y < after.getHeight(); ++y)
                for (int x = 0; x < after.getWidth(); ++x)
                    if (after.getPixelAt (x, y) != before.getPixelAt (x, y) && ! may.containsPoint (x, y))
                        if (++stray < 4) std::printf ("  changed outside the redrawn areas: %d, %d\n", x, y);
            CHECK (stray == 0, "state %d: %d pixels change outside the redrawn areas", s, stray);
        }
        close (proc, e);
    }

    // Drawing cost: the fixed artwork is a stored picture; only the live areas are redrawn when something changes
    for (float s : { 1.0f, 2.0f })
    {
        Proc proc; prepare (proc);
        run (proc, buf (onMsg (60)));
        proc.setZoom (s > 1.5f ? 4 : 1);
        auto e = open (proc);
        DtPanel& panel = panelOf (*e);
        juce::Image img (juce::Image::ARGB, e->getWidth(), e->getHeight(), true);
        juce::RectangleList<int> liveRects;
        for (const auto& a : DtPanel::liveAreas())
            liveRects.add (a.toFloat().transformedBy (juce::AffineTransform::scale (s)).getSmallestIntegerContainer());
        auto timeIt = [&] (bool liveOnly, int n)
        {
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < n; ++i)
            {
                juce::Graphics g (img);
                if (liveOnly) g.reduceClipRegion (liveRects);
                e->paintEntireComponent (g, true);
            }
            return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count() / n;
        };
        auto& backdrop = panel.getBackdrop();
        backdrop.setBufferedToImage (false);
        timeIt (false, 3);
        const double whole = timeIt (false, 20);
        backdrop.setBufferedToImage (true);
        timeIt (true, 3);
        const double tick = timeIt (true, 60);
        std::printf ("drawing at size %.0f%%: live update %.2f ms, whole panel every time %.2f ms\n", s * 100.0f, tick, whole);
        CHECK (tick < 0.6 * whole, "size %.0f%%: the live update (%.2f ms) is much lighter than the whole panel (%.2f ms)", s * 100.0f, tick, whole);
        CHECK (tick < 6.0, "size %.0f%%: the live update takes %.2f ms (limit 6 ms; 30 updates a second)", s * 100.0f, tick);
        close (proc, e);
    }
}

static void writeSnapshots (const juce::File& dir)
{
    dir.createDirectory();
    auto shoot = [&] (const char* name, std::function<void (Proc&)> setup, int zoom = 1)
    {
        Proc proc; prepare (proc);
        proc.setZoom (zoom);
        setup (proc);
        auto e = open (proc);
        panelOf (*e).refresh();
        const float s = Proc::kZooms[zoom];
        const auto image = e->createComponentSnapshot (e->getLocalBounds(), true, 1.0f);
        juce::ignoreUnused (s);
        juce::PNGImageFormat png;
        juce::FileOutputStream os (dir.getChildFile (name));
        os.setPosition (0); os.truncate();
        png.writeImageToStream (image, os);
        close (proc, e);
        std::printf ("wrote %s\n", dir.getChildFile (name).getFullPathName().toRawUTF8());
    };
    shoot ("panel-1-default.png", [] (Proc&) {});
    shoot ("panel-2-note-held.png", [] (Proc& p) { set (p, G (0).chance, 100); set (p, G (1).chance, 0); run (p, buf (onMsg (60))); });
    shoot ("panel-3-everything-on.png", [] (Proc& p) { setState (p, 1); run (p, buf (onMsg (22))); });
    shoot ("panel-4-send-cc.png", [] (Proc& p) { setState (p, 2); run (p, buf (onMsg (60))); });
    shoot ("panel-5-size-75.png", [] (Proc& p) { run (p, buf (onMsg (60))); }, 0);
    shoot ("panel-6-size-200.png", [] (Proc& p) { run (p, buf (onMsg (60))); }, 4);
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    bool writeGolden = false;
    juce::File goldenDir (DICHOTOMY_GOLDEN_DIR);
    for (int i = 1; i < argc; ++i)
    {
        if (juce::String (argv[i]) == "--write-golden") writeGolden = true;
        if (juce::String (argv[i]) == "--snapshot" && i + 1 < argc)
        {
            writeSnapshots (juce::File::getCurrentWorkingDirectory().getChildFile (argv[i + 1]));
            return 0;
        }
    }
    if (writeGolden) { writeGoldenFiles (goldenDir); return 0; }
    testControlList (goldenDir);
    testOldProjects (goldenDir);
    testFlags();
    testMidiPath();
    testAutomation();
    testStops();
    fuzz (false, 777);
    fuzz (true, 4242);
    testPanel();
    std::printf ("plugin checks: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
