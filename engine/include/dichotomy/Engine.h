// Dichotomy Tree engine: two coin-toss gates for MIDI notes.
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The decision logic (probability table, the comparison with a random number, Toggle and Latch) is ported from the
// firmware of Mutable Instruments Branches, Copyright 2012 Emilie Gillet, GPL-3.0-or-later
// (github.com/pichenettes/eurorack, branches/branches.cc). CHANGED from the original (2026): rewritten in portable
// C++ for MIDI notes instead of gate voltages. engine/tests/firmware_test.cpp runs the unchanged firmware file next
// to this engine and compares their outputs.
//
// Plain C++17, no JUCE, no allocation. Output goes to a Sink (the plugin turns it into MIDI at the same sample).
//
// Rules (also in the README):
//   - Every trigger note gets its own coin toss and holds its output until it is released.
//   - Note-offs come from the record made at note-on, never from the current settings. A setting changed while a note
//     is held applies from the next trigger. Exceptions, which end what is sounding at once: Latch switched off,
//     Send as, the MIDI out channel, transport stop, All Notes Off / All Sound Off.
//   - Outputs that give the same pitch share it: a new hit retriggers it, and the last holder ends it.
//   - Latch (as the module): one output of the gate stays on until the other one fires. The same side again does not
//     retrigger (unless the note it should play has changed, which can happen with "As played"). Switched on while a
//     trigger is held, it latches that trigger's output.
//   - CC (Send as CC or Both): 127 when an output goes on, 0 when it goes off.

#pragma once
#include <cstdint>

namespace dichotomy
{
    inline constexpr int kNumGates   = 2;
    inline constexpr int kNumOutputs = 4;            // 1A, 1B, 2A, 2B (output = gate * 2 + side; side 0 = A, 1 = B)
    inline constexpr int kCcNumber[kNumOutputs] = { 75, 76, 77, 78 };
    inline constexpr int kDefaultChannel = 11;       // no other particledots plugin uses channel 11
    inline constexpr int kMaxCvCc = 119;

    // Trigger input settings
    inline constexpr int kInputAny  = -1;            // any note
    inline constexpr int kInputSame = -2;            // gate 2 only: what gate 1 hears (the module's normalling)
    // Output note settings
    inline constexpr int kNoteOff      = -1;         // the output plays no note
    inline constexpr int kNoteAsPlayed = -2;         // the output plays the trigger's own pitch

    enum SendAs { sendNote = 0, sendCc = 1, sendBoth = 2 };

    // ---- the module's decision logic -----------------------------------------------------------------------------

    // The firmware's table: knob reading 0..255 to a 16-bit threshold (two steps of dead travel at each end).
    extern const uint16_t kLinearTable[256];

    // Chance of B in percent (knob plus CV, any value; clamped) to the firmware's reading. The module's circuit turns
    // the reading round: knob fully right (100 % B) reads 0.
    int readingFor (double chancePercent);

    // The firmware's coin: true = B (or, with Toggle on, "switch sides").
    inline bool toss (uint16_t random, uint16_t threshold) { return random >= threshold && threshold != 65535; }

    // ---- settings ------------------------------------------------------------------------------------------------

    struct GateSettings
    {
        int  chance = 50;           // 0..100, chance of B
        bool toggle = false;
        bool latch  = false;
        int  note[2] = { 36, 38 };  // outputs A and B: 0..127, kNoteOff or kNoteAsPlayed
        int  cvCc = 0;              // 0 = off, 1..119: that controller's value is added to the chance (127 = +100 %)
    };

    struct Settings
    {
        int  input1 = kInputAny;    // kInputAny or 0..127
        int  input2 = kInputSame;   // kInputSame, kInputAny or 0..127
        GateSettings gate[kNumGates] = { { 50, false, false, { 36, 38 }, 0 }, { 50, false, false, { 42, 46 }, 0 } };
        int  sendAs = sendNote;
        int  channel = kDefaultChannel;   // 1..16
        bool repeatable = false;
        int  seed = 1;
    };

    // Which gates a note-on triggers: bit 0 = gate 1, bit 1 = gate 2. 0 = not a trigger (it passes through).
    int gatesFor (const Settings& s, int note);

    // The host's transport at the start of a block.
    struct Transport
    {
        bool   playing = false;
        bool   havePosition = false;
        double ppq = 0.0;             // quarter notes at the block's first sample
        double ppqPerSample = 0.0;
        bool   looping = false;       // Cycle
        double loopStart = 0.0, loopEnd = 0.0;
    };

    // Receives the engine's output. Status: 0x80 note-off, 0x90 note-on, 0xA0 poly aftertouch, 0xB0 controller,
    // plus the channel 0..15.
    struct Sink
    {
        virtual ~Sink() = default;
        virtual void send (int sampleOffset, int status, int data1, int data2) = 0;
    };

    class NoteEngine
    {
    public:
        NoteEngine() { clear(); }

        // Everything off and forgotten (no messages).
        void clear();

        // The settings for what comes next. Ends what is sounding first where a change requires it (see the top).
        void setSettings (const Settings& s, int offset, Sink& out);
        const Settings& settings() const { return set_; }

        // The transport for this block. A stop switches everything off. A start begins the Repeatable history again.
        void setTransport (const Transport& t, Sink& out);

        // A key goes down (velocity 0 = up). Returns true if it was a trigger (the caller must not pass it on).
        bool noteOn (int channel, int note, int velocity, int offset, Sink& out);
        // A key goes up. Returns true if it belongs to a trigger (nothing to pass on).
        bool noteOff (int channel, int note, int releaseVelocity, int offset, Sink& out);
        // Poly aftertouch of a trigger key goes to the notes it is holding. False: not a trigger key.
        bool polyPressure (int channel, int note, int value, int offset, Sink& out);
        // A controller. Returns true if it is a CV controller (used up; do not pass it on).
        bool controller (int number, int value);

        // Everything off (stop, reset, All Notes Off). Keys still down are remembered: their release is swallowed.
        void allOff (int offset, Sink& out);
        // Only what Latch is holding (the bypassed path).
        void releaseLatched (int offset, Sink& out);
        // A key went down while bypassed (its note went round the engine): its release must be passed on.
        void forgetKey (int channel, int note);

        // Repeatable's history: both gates' remembered side back to A.
        void resetHistory();

        // Random numbers for the coin when Repeatable is off or the transport is stopped.
        void setSeed (uint32_t seed) { rng_ = seed ? seed : 1u; }
        // Tests only: take the 16-bit random number from here instead.
        void setRandomHook (uint16_t (*hook) (void*, int gate), void* context) { hook_ = hook; hookContext_ = context; }

        // For the tests and the panel.
        bool outputOn (int output) const { return level_[output] > 0; }
        int  hits (int output) const { return hits_[output]; }     // counts every trigger that went to this output
        float cv (int gate) const { return cv_[gate]; }            // 0..1
        double chanceNow (int gate) const;                         // knob + CV, 0..100
        bool isSounding (int pitch) const { return noteCount_[pitch & 127] > 0; }
        int  soundingCount() const;

    private:
        struct Part { bool used; bool holding; uint8_t output; int16_t pitch; uint32_t order; };
        // passed: the key's note-on went round the engine, so its note-off must be passed on too.
        struct Record { bool active; bool cut; bool passed; Part part[kNumGates]; };

        Settings set_;
        Transport transport_;
        Record   rec_[16][128];
        int      noteCount_[128];
        int      level_[kNumOutputs];
        bool     latched_[kNumOutputs];
        int      latchPitch_[kNumOutputs];
        int      hits_[kNumOutputs];
        uint32_t order_;                      // counts the triggers, to know which held key is the latest
        float    cv_[kNumGates];
        bool     previous_[kNumGates];
        double   lastPosition_;     // Repeatable: the latest song position seen, to notice a jump back
        uint32_t rng_ = 0x9E3779B9u;
        uint16_t (*hook_) (void*, int) = nullptr;
        void*    hookContext_ = nullptr;

        bool notesOut() const { return set_.sendAs != sendCc; }
        bool ccOut() const    { return set_.sendAs != sendNote; }
        int  channelBits() const { return (set_.channel - 1) & 15; }

        int  decide (int gate, int note, int offset);   // 0 = A, 1 = B
        void hold (int output, int pitch, int velocity, int offset, Sink& out);
        void drop (int output, int pitch, int releaseVelocity, int offset, Sink& out);
        void silence (int output, int offset, Sink& out);
        void releaseKey (Record& r, int releaseVelocity, int offset, Sink& out);
        void releaseAll (int offset, Sink& out);
        void unlatch (int gate, int offset, Sink& out);
        void latchOn (int gate, int offset, Sink& out);
        void seePosition (double ppq);
    };
}
