// Dichotomy Tree engine self-test. No plugin framework: runs on any computer.
// (The comparison with the module's firmware is in firmware_test.cpp.)

#include "dichotomy/Engine.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <random>
#include <vector>

using namespace dichotomy;

static int checks = 0, failures = 0;
#define CHECK(cond, ...)                                              \
    do { ++checks; if (! (cond)) { ++failures; if (failures < 25) {   \
        std::printf ("FAIL line %d: %s  ", __LINE__, #cond);          \
        std::printf (__VA_ARGS__); std::printf ("\n"); } } } while (0)

struct Msg { int offset, status, d1, d2; };

// Collects the messages and keeps what a synthesiser would be doing with them.
struct Synth : Sink
{
    std::vector<Msg> log;
    int note[16][128] = {};
    int cc[16][128] = {};
    int doubleOn = 0, strayOff = 0, noteOns = 0;
    void send (int offset, int status, int d1, int d2) override
    {
        log.push_back ({ offset, status, d1, d2 });
        const int ch = status & 15, type = status & 0xf0;
        if (type == 0x90) { if (note[ch][d1] > 0) ++doubleOn; note[ch][d1] = 1; ++noteOns; }
        if (type == 0x80) { if (note[ch][d1] == 0) ++strayOff; note[ch][d1] = 0; }
        if (type == 0xB0) cc[ch][d1] = d2;
    }
    int sounding() const { int n = 0; for (auto& c : note) for (int v : c) n += v; return n; }
    int ccHigh() const { int n = 0; for (auto& c : cc) for (int v : c) n += v > 0 ? 1 : 0; return n; }
    // The messages since the last call, as text: "+36 -36 cc75=127".
    std::string take()
    {
        std::string s;
        for (const auto& m : log)
        {
            if (! s.empty()) s += ' ';
            if ((m.status & 0xf0) == 0x90) s += "+" + std::to_string (m.d1);
            else if ((m.status & 0xf0) == 0x80) s += "-" + std::to_string (m.d1);
            else if ((m.status & 0xf0) == 0xB0) s += "cc" + std::to_string (m.d1) + "=" + std::to_string (m.d2);
            else s += "p" + std::to_string (m.d1);
        }
        log.clear();
        return s;
    }
};

static Settings with (int chance1, int chance2)
{
    Settings s;
    s.gate[0].chance = chance1;
    s.gate[1].chance = chance2;
    return s;
}
#define IS(expected) do { const std::string got = o.take(); CHECK (got == expected, "got '%s', expected '%s'", got.c_str(), expected); } while (0)

static void testRouting()
{
    Settings s;
    CHECK (gatesFor (s, 60) == 3, "defaults: any note triggers both gates");
    s.input1 = 36;
    CHECK (gatesFor (s, 36) == 3 && gatesFor (s, 37) == 0, "gate 2 follows gate 1");
    s.input2 = 38;
    CHECK (gatesFor (s, 36) == 1 && gatesFor (s, 38) == 2 && gatesFor (s, 40) == 0, "two cables");
    s.input1 = kInputAny;
    CHECK (gatesFor (s, 38) == 2 && gatesFor (s, 40) == 1, "gate 1 'any' leaves out gate 2's note");
    s.input1 = 36; s.input2 = kInputAny;
    CHECK (gatesFor (s, 36) == 1 && gatesFor (s, 40) == 2, "gate 2 'any' leaves out gate 1's note");
    s.input1 = kInputAny; s.input2 = kInputAny;
    CHECK (gatesFor (s, 40) == 3, "both any");
    s.input1 = 36; s.input2 = 36;
    CHECK (gatesFor (s, 36) == 3, "same note on both");
}

static void testBasics()
{
    NoteEngine e; Synth o;
    e.setSettings (with (0, 100), 0, o);
    CHECK (e.noteOn (0, 60, 100, 0, o), "a trigger is used up");
    CHECK (o.log.size() == 2 && o.log[0].status == (0x90 | 10) && o.log[0].d2 == 100, "channel 11, the trigger's velocity");
    IS ("+36 +46");                                    // gate 1 A, gate 2 B
    CHECK (e.outputOn (0) && ! e.outputOn (1) && e.outputOn (3), "lamps");
    CHECK (e.noteOff (0, 60, 33, 5, o), "its release is used up");
    CHECK (o.log.size() == 2 && o.log[0].d2 == 33 && o.log[0].offset == 5, "release velocity and sample kept");
    IS ("-36 -46");
    CHECK (! e.noteOff (0, 61, 0, 0, o), "an unknown release passes on");

    // The same key again without a release ends the first one.
    e.noteOn (0, 60, 100, 0, o); o.take();
    e.noteOn (0, 60, 100, 0, o); IS ("-36 -46 +36 +46");
    e.noteOn (0, 60, 0, 0, o);   IS ("-36 -46");       // velocity 0 = release

    // Two keys on the same output note: a new hit retriggers it, the last one ends it.
    e.noteOn (0, 60, 100, 0, o); o.take();
    e.noteOn (0, 62, 100, 0, o); IS ("-36 +36 -46 +46");
    e.noteOff (0, 60, 0, 0, o);  IS ("");
    e.noteOff (0, 62, 0, 0, o);  IS ("-36 -46");

    // Settings changed while held: the release matches what was sent.
    Settings s = with (0, 100);
    e.setSettings (s, 0, o);
    e.noteOn (0, 60, 100, 0, o); o.take();
    s.gate[0].note[0] = 50; s.gate[0].chance = 100; s.input1 = 5;
    e.setSettings (s, 0, o); IS ("");
    CHECK (e.noteOff (0, 60, 0, 0, o), "still known"); IS ("-36 -46");

    // As played, and Off.
    e.clear(); s = with (0, 0);
    s.gate[0].note[0] = kNoteAsPlayed; s.gate[1].note[0] = kNoteOff;
    e.setSettings (s, 0, o);
    e.noteOn (0, 72, 90, 0, o); IS ("+72");
    CHECK (e.outputOn (2), "an Off output still goes on (lamp and CC)");
    e.noteOn (0, 74, 90, 0, o); IS ("+74");
    e.polyPressure (0, 74, 55, 0, o); IS ("p74");
    e.noteOff (0, 72, 0, 0, o); IS ("-72");
    e.noteOff (0, 74, 0, 0, o); IS ("-74");

    // A note that is not a trigger passes on; so does its release, even if the settings change in between.
    e.clear(); s = with (0, 0); s.input1 = 36;
    e.setSettings (s, 0, o);
    CHECK (! e.noteOn (0, 40, 100, 0, o) && ! e.noteOff (0, 40, 0, 0, o), "passes through"); IS ("");
    CHECK (! e.noteOn (0, 40, 100, 0, o), "passes through");
    s.input1 = 40; e.setSettings (s, 0, o);
    CHECK (! e.noteOff (0, 40, 0, 0, o), "its release still passes through"); IS ("");
    // A held trigger pressed again after it stopped being a trigger: nothing is left sounding.
    e.noteOn (0, 40, 100, 0, o); o.take();
    s.input1 = 36; e.setSettings (s, 0, o);
    CHECK (! e.noteOn (0, 40, 100, 0, o), "now passes through"); IS ("-36 -42");
    CHECK (! e.noteOff (0, 40, 0, 0, o), "release passes through");
}

static void testChances()
{
    for (int chance : { 0, 1, 25, 50, 75, 99, 100 })
    {
        NoteEngine e; Synth o;
        e.setSettings (with (chance, 50), 0, o);
        const int n = 200000;
        int b = 0, both[2][2] = {};
        for (int i = 0; i < n; ++i)
        {
            const int h1 = e.hits (1), h3 = e.hits (3);
            e.noteOn (0, 60, 100, 0, o);
            const int g1 = e.hits (1) - h1, g2 = e.hits (3) - h3;
            b += g1; ++both[g1][g2];
            e.noteOff (0, 60, 0, 0, o);
            o.log.clear();
        }
        const double got = 100.0 * b / n;
        CHECK (std::fabs (got - chance) < 0.9, "chance %d %%: B %.2f %%", chance, got);
        if (chance == 0 || chance == 100) CHECK (b == (chance == 0 ? 0 : n), "%d %% is certain (%d)", chance, b);
        if (chance == 50)
            for (auto& row : both)
                for (int v : row) CHECK (std::fabs (v / (double) n - 0.25) < 0.01, "the two gates toss their own coins (%d)", v);
    }
}

static void testToggle()
{
    NoteEngine e; Synth o;
    Settings s = with (0, 100);
    s.gate[0].toggle = s.gate[1].toggle = true;
    e.setSettings (s, 0, o);
    std::string seq;
    for (int i = 0; i < 6; ++i) { e.noteOn (0, 60, 100, 0, o); e.noteOff (0, 60, 0, 0, o); seq += o.take() + "|"; }
    CHECK (seq == "+36 +46 -36 -46|+36 +42 -36 -42|+36 +46 -36 -46|+36 +42 -36 -42|+36 +46 -36 -46|+36 +42 -36 -42|",
           "0 %%: stays, 100 %%: alternates (%s)", seq.c_str());
}

static void testLatch()
{
    NoteEngine e; Synth o;
    Settings s = with (0, 0);
    s.input1 = kInputAny; s.input2 = 5;                // gate 2 out of the way
    s.gate[0].latch = true;
    e.setSettings (s, 0, o);
    e.noteOn (0, 60, 100, 0, o); IS ("+36");
    e.noteOff (0, 60, 0, 0, o);  IS ("");              // held by the latch
    e.noteOn (0, 62, 100, 0, o); IS ("");              // the same side again: no new note
    e.noteOff (0, 62, 0, 0, o);  IS ("");
    s.gate[0].chance = 100; e.setSettings (s, 0, o);
    e.noteOn (0, 60, 100, 0, o); IS ("-36 +38");       // the other side takes over
    e.noteOff (0, 60, 0, 0, o);  IS ("");
    CHECK (! e.outputOn (0) && e.outputOn (1), "one lamp");

    // A new note number on the same output retriggers.
    s.gate[0].note[1] = 40; e.setSettings (s, 0, o); IS ("");
    e.noteOn (0, 60, 100, 0, o); IS ("+40 -38");
    e.noteOff (0, 60, 0, 0, o);

    // Latch off, no key down: ends at once.
    s.gate[0].latch = false; e.setSettings (s, 0, o); IS ("-40");

    // Latch off while the key is down: stays until the release.
    s.gate[0].latch = true; e.setSettings (s, 0, o);
    e.noteOn (0, 60, 100, 0, o); IS ("+40");
    s.gate[0].latch = false; e.setSettings (s, 0, o); IS ("");
    e.noteOff (0, 60, 0, 0, o); IS ("-40");

    // Latch on while the key is down: that output is latched.
    e.noteOn (0, 60, 100, 0, o); IS ("+40");
    s.gate[0].latch = true; e.setSettings (s, 0, o); IS ("");
    e.noteOff (0, 60, 0, 0, o); IS ("");
    CHECK (e.outputOn (1), "latched");
    e.releaseLatched (0, o); IS ("-40");

    // Latch on with two keys on different outputs: the latest one stays.
    s.gate[0].latch = false; s.gate[0].chance = 0; e.setSettings (s, 0, o);
    e.noteOn (0, 60, 100, 0, o); IS ("+36");
    s.gate[0].chance = 100; e.setSettings (s, 0, o);
    e.noteOn (0, 62, 100, 0, o); IS ("+40");
    s.gate[0].latch = true; e.setSettings (s, 0, o); IS ("-36");
    e.noteOff (0, 60, 0, 0, o); e.noteOff (0, 62, 0, 0, o); IS ("");
    e.allOff (0, o); IS ("-40");

    // Latch on after the latest key was let go: the key still down is the one that is latched.
    s.gate[0].latch = false; s.gate[0].chance = 0; e.setSettings (s, 0, o);
    e.noteOn (0, 60, 100, 0, o); IS ("+36");
    s.gate[0].chance = 100; e.setSettings (s, 0, o);
    e.noteOn (0, 62, 100, 0, o); IS ("+40");
    e.noteOff (0, 62, 0, 0, o);  IS ("-40");
    s.gate[0].latch = true; e.setSettings (s, 0, o); IS ("");
    e.noteOff (0, 60, 0, 0, o); IS ("");
    CHECK (e.outputOn (0) && ! e.outputOn (1), "A is latched");
    e.allOff (0, o); IS ("-36");

    // As played with Latch: a different pitch on the same side replaces the held one.
    s.gate[0].note[1] = kNoteAsPlayed; e.setSettings (s, 0, o);
    e.noteOn (0, 70, 100, 0, o); IS ("+70");
    e.noteOff (0, 70, 0, 0, o);
    e.noteOn (0, 71, 100, 0, o); IS ("+71 -70");
    e.noteOn (0, 71, 100, 0, o); IS ("");
    e.noteOff (0, 71, 0, 0, o);
    e.allOff (0, o); IS ("-71");
    CHECK (o.sounding() == 0 && o.doubleOn == 0 && o.strayOff == 0, "clean (%d %d %d)", o.sounding(), o.doubleOn, o.strayOff);
}

static void testSendAs()
{
    NoteEngine e; Synth o;
    Settings s = with (0, 100);
    s.sendAs = sendCc;
    e.setSettings (s, 0, o);
    e.noteOn (0, 60, 100, 0, o); IS ("cc75=127 cc78=127");
    e.noteOn (0, 62, 100, 0, o); IS ("");              // already high
    e.noteOff (0, 60, 0, 0, o);  IS ("");
    e.noteOff (0, 62, 0, 0, o);  IS ("cc75=0 cc78=0");
    s.sendAs = sendBoth; e.setSettings (s, 0, o);
    e.noteOn (0, 60, 100, 0, o); IS ("+36 cc75=127 +46 cc78=127");
    // Changing Send as or the channel ends everything, on the old channel, and starts nothing.
    s.sendAs = sendNote; e.setSettings (s, 0, o); IS ("-36 cc75=0 -46 cc78=0");
    e.noteOff (0, 60, 0, 0, o); IS ("");
    e.noteOn (0, 60, 100, 0, o); o.take();
    s.channel = 3; e.setSettings (s, 0, o);
    CHECK (o.log.size() == 2 && o.log[0].status == (0x80 | 10), "offs on the old channel");
    IS ("-36 -46");
    e.noteOff (0, 60, 0, 0, o); IS ("");
    e.noteOn (0, 60, 100, 0, o);
    CHECK (o.log.size() == 2 && o.log[0].status == (0x90 | 2), "new channel");
    e.noteOff (0, 60, 0, 0, o);
}

static void testCv()
{
    NoteEngine e; Synth o;
    Settings s = with (0, 0);
    e.setSettings (s, 0, o);
    CHECK (! e.controller (1, 127), "CV off: the controller passes on");
    s.gate[0].cvCc = 1; e.setSettings (s, 0, o);
    CHECK (e.controller (1, 127) && ! e.controller (2, 127), "only the chosen controller is used");
    CHECK (e.chanceNow (0) > 99.9 && e.chanceNow (1) < 0.1, "127 adds 100 %% (%.1f)", e.chanceNow (0));
    e.noteOn (0, 60, 100, 0, o); IS ("+38 +42");
    e.noteOff (0, 60, 0, 0, o); o.take();
    s.gate[0].chance = 30; e.setSettings (s, 0, o);
    e.controller (1, 64);
    CHECK (std::fabs (e.chanceNow (0) - (30.0 + 100.0 * 64.0 / 127.0)) < 0.01, "added to the knob (%.2f)", e.chanceNow (0));
    s.gate[0].cvCc = 2; e.setSettings (s, 0, o);
    CHECK (std::fabs (e.chanceNow (0) - 30.0) < 0.01, "another controller chosen: starts from 0");
    s.gate[1].cvCc = 2; e.setSettings (s, 0, o);
    CHECK (e.controller (2, 127) && e.cv (0) > 0.99f && e.cv (1) > 0.99f, "both gates can share one");
}

static void testStops()
{
    NoteEngine e; Synth o;
    Settings s = with (0, 100);
    s.gate[1].latch = true;
    e.setSettings (s, 0, o);
    Transport t; t.playing = true;
    e.setTransport (t, o);
    e.noteOn (0, 60, 100, 0, o); IS ("+36 +46");
    t.playing = false;
    e.setTransport (t, o); IS ("-36 -46");
    CHECK (e.noteOff (0, 60, 0, 0, o), "the cut key's release is swallowed"); IS ("");
    e.noteOn (0, 60, 100, 0, o); o.take();
    e.releaseLatched (0, o); IS ("-46");               // bypass: only the latch
    e.forgetKey (0, 61);
    CHECK (! e.noteOff (0, 61, 0, 0, o), "a key played while bypassed passes its release");
    e.noteOff (0, 60, 0, 0, o); IS ("-36");
    CHECK (o.sounding() == 0 && o.doubleOn == 0 && o.strayOff == 0, "clean");
}

// Plays triggers at fixed musical positions and returns which output each went to.
struct Song
{
    double bpm = 117.0, rate = 48000.0;
    double loopBeats = 0.0;          // 0 = no Cycle
    bool splitAtLoop = true;         // a host block ends exactly at the Cycle's end, or runs over it
    std::vector<double> beats;       // trigger positions (inside the Cycle if there is one)

    std::string play (const Settings& s, int block, int laps, double startBeat, uint32_t seed, bool playing = true)
    {
        NoteEngine e; Synth o; e.setSeed (seed);
        e.setSettings (s, 0, o);
        const double inc = bpm / (60.0 * rate);
        const double end = loopBeats > 0.0 ? loopBeats * laps : 32.0;
        std::vector<std::pair<long long, double>> events;   // (sample from the start, beat)
        for (int lap = 0; lap < (loopBeats > 0.0 ? laps : 1); ++lap)
            for (double b : beats)
            {
                const double abs = b + loopBeats * lap;
                if (abs >= startBeat) events.push_back ({ (long long) std::llround ((abs - startBeat) / inc), b });
            }
        std::string out;
        size_t next = 0;
        long long pos = 0;
        const long long total = (long long) ((end - startBeat) / inc) + block;
        while (pos < total)
        {
            int n = block;
            Transport t;
            t.playing = playing; t.havePosition = true; t.ppqPerSample = inc;
            double ppq = startBeat + (double) pos * inc;
            if (loopBeats > 0.0)
            {
                t.looping = true; t.loopStart = 0.0; t.loopEnd = loopBeats;
                ppq = std::fmod (ppq, loopBeats);
                if (splitAtLoop)
                {
                    const long long left = (long long) std::ceil ((loopBeats - ppq) / inc);
                    if (left > 0 && left < n) n = (int) left;
                }
            }
            t.ppq = ppq;
            e.setTransport (t, o);
            for (; next < events.size() && events[next].first < pos + n; ++next)
            {
                const int at = (int) (events[next].first - pos);
                const int a = e.hits (0), c = e.hits (2);
                e.noteOn (0, 60, 100, at, o);
                out += e.hits (0) > a ? 'A' : 'B';
                out += e.hits (2) > c ? 'a' : 'b';
                e.noteOff (0, 60, 0, at, o);
            }
            pos += n;
        }
        CHECK (next == events.size(), "all triggers played");
        return out;
    }
};

static void testRepeatable()
{
    Song song;
    for (int i = 0; i < 128; ++i) song.beats.push_back (i * 0.25);
    for (bool toggle : { false, true })
    {
        Settings s = with (50, 50);
        s.repeatable = true;
        s.gate[0].toggle = s.gate[1].toggle = toggle;
        const std::string a = song.play (s, 64, 1, 0.0, 1);
        CHECK (a.size() == 256, "all triggers");
        for (int block : { 1, 17, 256, 1024, 4096 })
        {
            const std::string b = song.play (s, block, 1, 0.0, 999);   // another start for the running numbers
            CHECK (a == b, "toggle %d: the same song gives the same result at block size %d", toggle, block);
        }
        Settings other = s; other.seed = 2;
        CHECK (a != song.play (other, 64, 1, 0.0, 1), "another seed, another result");
        const std::string fromBar3 = song.play (s, 64, 1, 8.0, 1);
        if (! toggle) CHECK (fromBar3 == a.substr (a.size() - fromBar3.size()), "starting later gives the same tosses");
        CHECK (a != song.play (s, 64, 1, 0.0, 5, false) , "stopped: not repeatable");
        Settings off = s; off.repeatable = false;
        CHECK (song.play (off, 64, 1, 0.0, 1) != song.play (off, 64, 1, 0.0, 2), "Repeatable off: random");
    }
    // Cycle: every lap the same, with blocks that stop at the Cycle's end and with blocks that run over it.
    for (int triggers : { 1, 2, 7, 16 })
        for (bool split : { true, false })
            for (int block : { 64, 511, 4096 })
            {
                Song c;
                c.loopBeats = 4.0; c.splitAtLoop = split;
                for (int i = 0; i < triggers; ++i) c.beats.push_back (4.0 * i / triggers);
                Settings s = with (60, 60);
                s.repeatable = true; s.gate[0].toggle = s.gate[1].toggle = true; s.seed = 3 + triggers;
                const std::string a = c.play (s, block, 6, 0.0, 1);
                const size_t lap = (size_t) triggers * 2;
                CHECK (a.size() == lap * 6, "six laps (%d)", (int) a.size());
                for (size_t k = 1; k < 6 && a.size() == lap * 6; ++k)
                    CHECK (a.substr (k * lap, lap) == a.substr (0, lap), "%d per lap, split %d, block %d: lap %d '%s' vs '%s'",
                           triggers, split, block, (int) k + 1, a.substr (k * lap, lap).c_str(), a.substr (0, lap).c_str());
            }
}

// Random playing with every setting changing under it.
static void testFuzz (unsigned seed)
{
    std::mt19937 rng (seed);
    auto pick = [&] (int n) { return (int) (rng() % (unsigned) n); };
    NoteEngine e; Synth o; e.setSeed (seed);
    Settings s;
    bool down[16][128] = {};
    Transport t;
    long long events = 0;
    for (int i = 0; i < 600000; ++i)
    {
        const int what = pick (100);
        const int ch = pick (2), note = 34 + pick (14);
        if (what < 35)      { e.noteOn (ch, note, 1 + pick (127), 0, o); down[ch][note] = true; }
        else if (what < 70) { e.noteOff (ch, note, pick (128), 0, o); down[ch][note] = false; }
        else if (what < 90)
        {
            const int g = pick (2);
            switch (pick (12))
            {
                case 0: s.input1 = pick (3) == 0 ? kInputAny : 34 + pick (14); break;
                case 1: s.input2 = pick (3) == 0 ? kInputSame : (pick (3) == 0 ? kInputAny : 34 + pick (14)); break;
                case 2: s.gate[g].chance = pick (101); break;
                case 3: s.gate[g].toggle = pick (2) == 0; break;
                case 4: s.gate[g].latch = pick (2) == 0; break;
                case 5: s.gate[g].note[pick (2)] = pick (5) == 0 ? kNoteOff : (pick (4) == 0 ? kNoteAsPlayed : 34 + pick (8)); break;
                case 6: if (pick (4) == 0) s.sendAs = pick (3); break;
                case 7: if (pick (4) == 0) s.channel = 1 + pick (16); break;
                case 8: s.gate[g].cvCc = pick (3); break;
                case 9: if (pick (4) == 0) s.repeatable = pick (2) == 0; break;
                default: break;
            }
            e.setSettings (s, 0, o);
        }
        else if (what < 92) { t.playing = pick (2) == 0; t.havePosition = true; t.ppq = pick (64) * 0.25; t.ppqPerSample = 0.00004; e.setTransport (t, o); }
        else if (what < 93) e.allOff (0, o);
        else if (what < 94) e.releaseLatched (0, o);
        else if (what < 95) e.forgetKey (ch, note);
        else if (what < 97) e.controller (1 + pick (2), pick (128));
        else                e.polyPressure (ch, note, pick (128), 0, o);
        ++events;
        CHECK (o.sounding() == e.soundingCount(), "event %d: synth %d, engine %d", i, o.sounding(), e.soundingCount());
        if (o.log.size() > 4000) o.log.clear();
    }
    // Let every key go and switch Latch off: nothing may be left.
    for (int ch = 0; ch < 16; ++ch)
        for (int n = 0; n < 128; ++n)
            if (down[ch][n]) e.noteOff (ch, n, 0, 0, o);
    s.gate[0].latch = s.gate[1].latch = false;
    e.setSettings (s, 0, o);
    CHECK (o.sounding() == 0 && e.soundingCount() == 0, "nothing left sounding (%d)", o.sounding());
    CHECK (o.ccHigh() == 0, "no CC left high (%d)", o.ccHigh());
    for (int n = 0; n < kNumOutputs; ++n) CHECK (! e.outputOn (n), "output %d off", n);
    CHECK (o.doubleOn == 0 && o.strayOff == 0, "%d doubled note-ons, %d stray note-offs", o.doubleOn, o.strayOff);
    std::printf ("stuck-note fuzz: %lld events, %d note-ons, %d left sounding\n", events, o.noteOns, o.sounding());
}

// CPU: a minute of 1,000 triggers a second (overlapping, both gates, notes and CC), with settings handed over every
// 64 samples. The build fails if the engine needs more than 0.5 % of one core.
static void testCpu()
{
    struct Null : Sink { long long n = 0; void send (int, int, int, int) override { ++n; } } o;
    NoteEngine e;
    Settings s = with (50, 50);
    s.sendAs = sendBoth; s.gate[0].toggle = true; s.gate[1].latch = true; s.repeatable = true;
    const double seconds = 60.0, rate = 48000.0;
    const long long total = (long long) (seconds * rate);
    Transport t; t.playing = true; t.havePosition = true; t.ppqPerSample = 120.0 / (60.0 * rate);
    long long next = 0; int k = 0;
    const auto begin = std::chrono::steady_clock::now();
    for (long long pos = 0; pos < total; pos += 64)
    {
        t.ppq = (double) pos * t.ppqPerSample;
        e.setSettings (s, 0, o);
        e.setTransport (t, o);
        for (; next < pos + 64; next += 48, ++k)       // every millisecond
        {
            const int at = (int) (next - pos);
            e.noteOn (0, 36 + k % 24, 100, at, o);
            e.noteOff (0, 36 + (k + 12) % 24, 0, at, o);
        }
    }
    const double used = std::chrono::duration<double> (std::chrono::steady_clock::now() - begin).count();
    const double percent = 100.0 * used / seconds;
    CHECK (o.n > 100000, "the load did something (%lld messages)", o.n);
    CHECK (percent < 0.5, "engine CPU %.3f %% of one core (limit 0.5 %%)", percent);
    std::printf ("engine CPU: %.3f %% of one core at 1,000 triggers a second (limit 0.5 %%)\n", percent);
}

int main()
{
    testRouting();
    testBasics();
    testChances();
    testToggle();
    testLatch();
    testSendAs();
    testCv();
    testStops();
    testRepeatable();
    for (unsigned seed = 2026; seed < 2034; ++seed) testFuzz (seed);
    testCpu();
    std::printf ("engine tests: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
