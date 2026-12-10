// The module's own firmware, run next to the engine.
//
// firmware/branches.cc is the UNCHANGED file from github.com/pichenettes/eurorack (Copyright 2012 Emilie Gillet,
// GPL-3.0-or-later), compiled here with stand-ins for the chip (stubs/). Both are given the same trigger, knob
// positions, Toggle and Latch settings and random numbers; after every pass of the firmware's loop the four outputs
// of both must be the same.
//
// One thing is deliberately different in the plugin and is therefore left out here: switching Latch off releases the
// held output at once, where the module waits for the next trigger to end.

#define main branches_firmware_main
#include "branches.cc"
#undef main

#include "dichotomy/Engine.h"

#include <cstdio>
#include <random>

static int checks = 0, failures = 0;

#define CHECK(cond, ...)                                              \
    do { ++checks; if (! (cond)) { ++failures; if (failures < 20) {   \
        std::printf ("FAIL line %d: %s  ", __LINE__, #cond);          \
        std::printf (__VA_ARGS__); std::printf ("\n"); } } } while (0)

namespace
{
    struct Done {};

    // What the engine sends, turned back into four output levels (each output has its own note).
    struct Levels : dichotomy::Sink
    {
        bool on[128] = {};
        int rises[128] = {};
        void send (int, int status, int d1, int) override
        {
            if ((status & 0xf0) == 0x90) { on[d1] = true; ++rises[d1]; }
            if ((status & 0xf0) == 0x80) on[d1] = false;
        }
    };

    dichotomy::NoteEngine engine;
    Levels levels;
    std::mt19937 rng (12345);

    long long step = 0, limit = 0;
    bool in[2] = { false, false };       // the two input jacks
    bool keyDown = false;
    bool patched2 = false;               // gate 2 has its own cable
    uint8_t knob[2] = { 128, 128 };
    int chance[2] = { 50, 50 };
    int edgesCompared = 0, outputsLit[4] = {};

    uint16_t sameRandom (void*, int gate)
    {
        // The firmware takes gate 1's number from the low half of its generator and gate 2's from the high half.
        return (uint16_t) (gate == 0 ? (rng_state & 0xffff) : (rng_state >> 16));
    }

    bool firmwareOut (int o)
    {
        switch (o)
        {
            case 0:  return out_1_a.value();
            case 1:  return out_1_b.value();
            case 2:  return out_2_a.value();
            default: return out_2_b.value();
        }
    }

    constexpr int kOutNote[4] = { 10, 11, 12, 13 };
    constexpr int kIn1 = 60, kIn2 = 62;
}

namespace avrlib
{
    uint8_t testReading (uint8_t channel) { return knob[1 - channel]; }   // "ADC pins are swapped" in the firmware

    void testStep()
    {
        // First compare what the last pass did.
        if (step > 0)
        {
            for (int o = 0; o < 4; ++o)
            {
                CHECK (levels.on[kOutNote[o]] == firmwareOut (o), "step %lld output %d: engine %d firmware %d (toggle %d%d latch %d%d)",
                       step, o, (int) levels.on[kOutNote[o]], (int) firmwareOut (o), toggle_mode[0], toggle_mode[1], latch_mode[0], latch_mode[1]);
                if (firmwareOut (o)) ++outputsLit[o];
            }
        }
        if (step >= limit) throw Done();
        ++step;

        // Change the input now and then (a trigger or a longer gate on jack 1, and on jack 2 when it is patched).
        const bool change1 = rng() % 5 == 0;
        const bool change2 = patched2 && rng() % 7 == 0;
        dichotomy::Settings s = engine.settings();
        // Toggle and Latch (Latch only goes on while running; see the top of the file) and the knobs, now and then.
        if (rng() % 211 == 0) { toggle_mode[0] = ! toggle_mode[0]; s.gate[0].toggle = toggle_mode[0]; }
        if (rng() % 223 == 0) { toggle_mode[1] = ! toggle_mode[1]; s.gate[1].toggle = toggle_mode[1]; }
        if (rng() % 977 == 0 && ! latch_mode[0]) { latch_mode[0] = true; s.gate[0].latch = true; }
        if (rng() % 983 == 0 && ! latch_mode[1]) { latch_mode[1] = true; s.gate[1].latch = true; }
        engine.setSettings (s, 0, levels);

        for (int g = 0; g < 2; ++g)
            p[g] = linear_table[knob[g]];   // the knob is already read when the inputs are looked at

        if (change1)
        {
            in[0] = ! in[0];
            // The plugin's gate follows a key: pressing it plays the trigger, letting go ends it.
            if (in[0]) engine.noteOn (0, kIn1, 100, 0, levels);
            else       engine.noteOff (0, kIn1, 0, 0, levels);
        }
        if (change2)
        {
            in[1] = ! in[1];
            if (in[1]) engine.noteOn (0, kIn2, 100, 0, levels);
            else       engine.noteOff (0, kIn2, 0, 0, levels);
        }
        in_1.level = ! in[0];                            // the jacks pull the pin low
        in_2.level = ! (patched2 ? in[1] : in[0]);
    }
}

int main()
{
    using namespace dichotomy;

    // The probability table is the firmware's, entry for entry.
    for (int i = 0; i < 256; ++i)
        CHECK (kLinearTable[i] == linear_table[i], "table entry %d: %u, firmware %u", i, kLinearTable[i], linear_table[i]);
    CHECK (readingFor (0) == 255 && readingFor (100) == 0, "the knob's ends read 255 and 0");
    CHECK (! toss (65535, kLinearTable[readingFor (0)]) && ! toss (0, kLinearTable[readingFor (0)]), "0 %% is always A");
    CHECK (toss (65535, kLinearTable[readingFor (100)]) && toss (0, kLinearTable[readingFor (100)]), "100 %% is always B");

    // Every knob position, with every combination of Toggle and Latch, with and without a second cable.
    long long total = 0;
    for (int patched = 0; patched < 2; ++patched)
        for (int modes = 0; modes < 16; ++modes)
            for (int c = 0; c <= 100; ++c)
            {
                engine.clear();
                levels = Levels();
                engine.setRandomHook (sameRandom, nullptr);
                patched2 = patched == 1;
                chance[0] = c;
                chance[1] = (c * 37 + 11) % 101;
                Settings s;
                s.input1 = kIn1;
                s.input2 = patched2 ? kIn2 : kInputSame;
                for (int g = 0; g < 2; ++g)
                {
                    s.gate[g].chance = chance[g];
                    s.gate[g].toggle = (modes & (1 << (g * 2))) != 0;
                    s.gate[g].latch  = (modes & (2 << (g * 2))) != 0;
                    s.gate[g].note[0] = kOutNote[g * 2];
                    s.gate[g].note[1] = kOutNote[g * 2 + 1];
                    knob[g] = (uint8_t) readingFor (chance[g]);
                }
                engine.setSettings (s, 0, levels);

                // A fresh module.
                for (int g = 0; g < 2; ++g)
                {
                    input_state[g] = false; previous_state[g] = false;
                    switch_state[g] = false; inhibit_switch[g] = false;
                    led_state[g] = 0; led_gate_delay[g] = 0;
                }
                out_1_a.Low(); out_1_b.Low(); out_2_a.Low(); out_2_b.Low();
                switch_1.High(); switch_2.High();
                in_1.High(); in_2.High();
                in[0] = in[1] = false;
                step = 0;
                limit = 1500;
                // Init() reads Toggle and Latch from the settings memory (stored inverted).
                testStoredModes = (uint8_t) modes;
                adc_channel = 0;
                try
                {
                    branches_firmware_main();     // the firmware's own main(): Init(), then its loop; testStep() leaves it
                }
                catch (const Done&) {}
                total += step;
            }

    for (int o = 0; o < 4; ++o) CHECK (outputsLit[o] > 10000, "output %d was exercised (%d)", o, outputsLit[o]);
    std::printf ("firmware tests: %d checks, %d failed (%lld passes of the firmware's loop compared)\n", checks, failures, total);
    return failures == 0 ? 0 : 1;
}
