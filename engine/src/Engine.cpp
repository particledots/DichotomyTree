// Dichotomy Tree engine. See include/dichotomy/Engine.h.
//
// SPDX-License-Identifier: GPL-3.0-or-later
// Decision logic ported from Mutable Instruments Branches, Copyright 2012 Emilie Gillet, GPL-3.0-or-later.
// CHANGED from the original (2026): see the header.

#include "dichotomy/Engine.h"

#include <cmath>
#include <cstring>

namespace dichotomy
{
    // The firmware's linear_table, copied unchanged (checked against the firmware file by the tests).
    const uint16_t kLinearTable[256] = {
          0,     0,   259,   518,   777,  1036,  1295,  1554,
       1813,  2072,  2331,  2590,  2849,  3108,  3367,  3626,
       3885,  4145,  4404,  4663,  4922,  5181,  5440,  5699,
       5958,  6217,  6476,  6735,  6994,  7253,  7512,  7771,
       8030,  8289,  8548,  8807,  9066,  9325,  9584,  9843,
      10102, 10361, 10620, 10879, 11138, 11397, 11656, 11915,
      12174, 12434, 12693, 12952, 13211, 13470, 13729, 13988,
      14247, 14506, 14765, 15024, 15283, 15542, 15801, 16060,
      16319, 16578, 16837, 17096, 17355, 17614, 17873, 18132,
      18391, 18650, 18909, 19168, 19427, 19686, 19945, 20204,
      20463, 20723, 20982, 21241, 21500, 21759, 22018, 22277,
      22536, 22795, 23054, 23313, 23572, 23831, 24090, 24349,
      24608, 24867, 25126, 25385, 25644, 25903, 26162, 26421,
      26680, 26939, 27198, 27457, 27716, 27975, 28234, 28493,
      28753, 29012, 29271, 29530, 29789, 30048, 30307, 30566,
      30825, 31084, 31343, 31602, 31861, 32120, 32379, 32638,
      32897, 33156, 33415, 33674, 33933, 34192, 34451, 34710,
      34969, 35228, 35487, 35746, 36005, 36264, 36523, 36782,
      37042, 37301, 37560, 37819, 38078, 38337, 38596, 38855,
      39114, 39373, 39632, 39891, 40150, 40409, 40668, 40927,
      41186, 41445, 41704, 41963, 42222, 42481, 42740, 42999,
      43258, 43517, 43776, 44035, 44294, 44553, 44812, 45072,
      45331, 45590, 45849, 46108, 46367, 46626, 46885, 47144,
      47403, 47662, 47921, 48180, 48439, 48698, 48957, 49216,
      49475, 49734, 49993, 50252, 50511, 50770, 51029, 51288,
      51547, 51806, 52065, 52324, 52583, 52842, 53101, 53361,
      53620, 53879, 54138, 54397, 54656, 54915, 55174, 55433,
      55692, 55951, 56210, 56469, 56728, 56987, 57246, 57505,
      57764, 58023, 58282, 58541, 58800, 59059, 59318, 59577,
      59836, 60095, 60354, 60613, 60872, 61131, 61390, 61650,
      61909, 62168, 62427, 62686, 62945, 63204, 63463, 63722,
      63981, 64240, 64499, 64758, 65017, 65276, 65535, 65535,
    };

    namespace
    {
        int clampInt (int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

        // The coin for Repeatable: the same seed, gate, position and note always give the same number.
        uint16_t positionRandom (int seed, int gate, long long tick, int note)
        {
            uint64_t x = (uint64_t) (uint32_t) seed;
            auto mix = [&x] (uint64_t v)
            {
                x += v + 0x9E3779B97F4A7C15ull;
                x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
                x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
                x ^= x >> 31;
            };
            mix (1); mix ((uint64_t) gate); mix ((uint64_t) tick); mix ((uint64_t) note);
            return (uint16_t) (x >> 48);
        }
    }

    int readingFor (double chancePercent)
    {
        double c = chancePercent;
        if (c < 0.0) c = 0.0;
        if (c > 100.0) c = 100.0;
        return clampInt ((int) std::floor ((100.0 - c) * 2.55 + 0.5), 0, 255);
    }

    int gatesFor (const Settings& s, int note)
    {
        const bool two = s.input2 >= 0;     // gate 2 has its own note
        const bool one = s.input1 >= 0;
        int g = 0;
        // "Any note" leaves out a note that belongs to the other gate (separate jacks).
        const bool hears1 = one ? note == s.input1 : ! (two && note == s.input2);
        bool hears2;
        if (s.input2 == kInputSame)     hears2 = hears1;
        else if (s.input2 == kInputAny) hears2 = ! (one && note == s.input1);
        else                            hears2 = note == s.input2;
        if (hears1) g |= 1;
        if (hears2) g |= 2;
        return g;
    }

    void NoteEngine::clear()
    {
        std::memset (rec_, 0, sizeof (rec_));
        std::memset (noteCount_, 0, sizeof (noteCount_));
        for (int o = 0; o < kNumOutputs; ++o) { level_[o] = 0; latched_[o] = false; latchPitch_[o] = -1; hits_[o] = 0; }
        order_ = 0;
        cv_[0] = cv_[1] = 0.0f;
        transport_ = Transport();
        resetHistory();
    }

    void NoteEngine::resetHistory()
    {
        previous_[0] = previous_[1] = false;
        lastPosition_ = -1.0e30;
    }

    // A position earlier than the one before means the song jumped back (Cycle, or the playhead was moved).
    void NoteEngine::seePosition (double ppq)
    {
        if (ppq < lastPosition_ - 1.0 / 960.0) previous_[0] = previous_[1] = false;
        lastPosition_ = ppq;
    }

    void NoteEngine::hold (int output, int pitch, int velocity, int offset, Sink& out)
    {
        if (pitch >= 0)
        {
            if (noteCount_[pitch]++ > 0)                    // already sounding: a new hit retriggers it
                out.send (offset, 0x80 | channelBits(), pitch, 0);
            out.send (offset, 0x90 | channelBits(), pitch, velocity);
        }
        if (level_[output]++ == 0 && ccOut())
            out.send (offset, 0xB0 | channelBits(), kCcNumber[output], 127);
    }

    void NoteEngine::drop (int output, int pitch, int releaseVelocity, int offset, Sink& out)
    {
        if (pitch >= 0 && noteCount_[pitch] > 0 && --noteCount_[pitch] == 0)
            out.send (offset, 0x80 | channelBits(), pitch, clampInt (releaseVelocity, 0, 127));
        if (level_[output] > 0 && --level_[output] == 0 && ccOut())
            out.send (offset, 0xB0 | channelBits(), kCcNumber[output], 0);
    }

    // Switch one output off completely: the latch and every key holding it (their later release does nothing for it).
    void NoteEngine::silence (int output, int offset, Sink& out)
    {
        if (level_[output] == 0) return;
        const int gate = output / 2;
        for (auto& channel : rec_)
            for (auto& r : channel)
            {
                Part& p = r.part[gate];
                if (r.active && p.used && p.holding && p.output == output)
                {
                    p.holding = false;
                    drop (output, p.pitch, 0, offset, out);
                }
            }
        if (latched_[output])
        {
            latched_[output] = false;
            drop (output, latchPitch_[output], 0, offset, out);
        }
    }

    void NoteEngine::releaseKey (Record& r, int releaseVelocity, int offset, Sink& out)
    {
        for (Part& p : r.part)
        {
            if (p.used && p.holding) drop (p.output, p.pitch, releaseVelocity, offset, out);
            p.used = p.holding = false;
        }
        r.active = false;
    }

    // Everything that is sounding ends; keys stay known, so their release is still used up.
    void NoteEngine::releaseAll (int offset, Sink& out)
    {
        for (int o = 0; o < kNumOutputs; ++o) silence (o, offset, out);
    }

    // Latch switched off: an output whose trigger keys are still down passes to them; otherwise it ends.
    void NoteEngine::unlatch (int gate, int offset, Sink& out)
    {
        for (int side = 0; side < 2; ++side)
        {
            const int o = gate * 2 + side;
            if (! latched_[o]) continue;
            for (auto& channel : rec_)
                for (auto& r : channel)
                {
                    Part& p = r.part[gate];
                    if (r.active && p.used && ! p.holding && p.output == o)
                    {
                        p.holding = true;                        // takes over without a new note
                        p.pitch = (int16_t) latchPitch_[o];
                        if (p.pitch >= 0) ++noteCount_[p.pitch];
                        ++level_[o];
                    }
                }
            latched_[o] = false;
            drop (o, latchPitch_[o], 0, offset, out);
        }
    }

    // Latch switched on: as on the module, an output that is on at that moment stays on. With several keys held that
    // is the output of the latest one still down.
    void NoteEngine::latchOn (int gate, int offset, Sink& out)
    {
        const Part* latest = nullptr;
        for (auto& channel : rec_)
            for (auto& r : channel)
            {
                const Part& p = r.part[gate];
                if (r.active && p.used && p.holding && (latest == nullptr || p.order > latest->order)) latest = &p;
            }
        if (latest == nullptr) return;
        const int o = latest->output;
        if (latched_[o]) return;
        latched_[o] = true;
        latchPitch_[o] = latest->pitch;
        if (latchPitch_[o] >= 0) ++noteCount_[latchPitch_[o]];
        ++level_[o];
        for (auto& channel : rec_)
            for (auto& r : channel)
            {
                Part& p = r.part[gate];
                if (r.active && p.used && p.holding && p.output == o)
                {
                    p.holding = false;
                    drop (o, p.pitch, 0, offset, out);
                }
            }
        silence (gate * 2 + (1 - (o & 1)), offset, out);
    }

    void NoteEngine::setSettings (const Settings& s, int offset, Sink& out)
    {
        Settings next = s;
        next.channel = clampInt (next.channel, 1, 16);
        if (next.sendAs != set_.sendAs || next.channel != set_.channel)
            releaseAll (offset, out);                       // on the old channel, as the old kind
        for (int g = 0; g < kNumGates; ++g)
        {
            if (set_.gate[g].latch && ! next.gate[g].latch) unlatch (g, offset, out);
            if (! set_.gate[g].latch && next.gate[g].latch) latchOn (g, offset, out);
            if (next.gate[g].cvCc != set_.gate[g].cvCc) cv_[g] = 0.0f;
        }
        if (next.repeatable != set_.repeatable) resetHistory();
        set_ = next;
    }

    void NoteEngine::setTransport (const Transport& t, Sink& out)
    {
        const bool was = transport_.playing;
        transport_ = t;
        if (was && ! t.playing) allOff (0, out);
        if (! was && t.playing && set_.repeatable) resetHistory();
        if (set_.repeatable && t.playing && t.havePosition) seePosition (t.ppq);
    }

    double NoteEngine::chanceNow (int gate) const
    {
        const double c = (double) set_.gate[gate].chance + 100.0 * (double) cv_[gate];
        return c < 0.0 ? 0.0 : (c > 100.0 ? 100.0 : c);
    }

    int NoteEngine::decide (int gate, int note, int offset)
    {
        uint16_t random;
        if (hook_ != nullptr)
        {
            random = hook_ (hookContext_, gate);
        }
        else if (set_.repeatable && transport_.playing && transport_.havePosition)
        {
            double ppq = transport_.ppq + (double) offset * transport_.ppqPerSample;
            const double length = transport_.loopEnd - transport_.loopStart;
            // A block that runs over the end of the Cycle: what lies past it belongs to the start again.
            if (transport_.looping && length > 0.0 && transport_.ppq < transport_.loopEnd && ppq >= transport_.loopEnd - 0.5 / 960.0)
                ppq -= length;
            const long long tick = std::llround (ppq * 960.0);      // Logic's own resolution
            seePosition (ppq);
            random = positionRandom (set_.seed, gate, tick, note);
        }
        else
        {
            rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;   // xorshift32
            random = (uint16_t) (rng_ >> 16);
        }

        bool outcome = toss (random, kLinearTable[readingFor (chanceNow (gate))]);
        if (set_.gate[gate].toggle) outcome = outcome != previous_[gate];
        previous_[gate] = outcome;
        return outcome ? 1 : 0;
    }

    bool NoteEngine::noteOn (int channel, int note, int velocity, int offset, Sink& out)
    {
        channel &= 15;
        note = clampInt (note, 0, 127);
        if (velocity <= 0) return noteOff (channel, note, 0, offset, out);
        velocity = clampInt (velocity, 1, 127);

        const int gates = gatesFor (set_, note);
        Record& r = rec_[channel][note];
        if (r.active) releaseKey (r, 0, offset, out);   // pressed again without a release
        if (gates == 0)
        {
            r.cut = false;      // this note passes through, so its release must too
            r.passed = true;
            return false;
        }
        r.active = true;
        r.cut = false;

        for (int g = 0; g < kNumGates; ++g)
        {
            if ((gates & (1 << g)) == 0) continue;
            const int side = decide (g, note, offset);
            const int o = g * 2 + side;
            const int setting = set_.gate[g].note[side];
            const int pitch = ! notesOut() || setting == kNoteOff ? -1 : (setting == kNoteAsPlayed ? note : clampInt (setting, 0, 127));
            Part& p = r.part[g];
            p.used = true;
            p.output = (uint8_t) o;
            p.pitch = (int16_t) pitch;
            p.order = ++order_;
            ++hits_[o];

            if (set_.gate[g].latch)
            {
                p.holding = false;                       // the latch holds the output, not the key
                silence (g * 2 + (1 - side), offset, out);
                if (latched_[o] && latchPitch_[o] == pitch) continue;   // same side again: no new note
                const bool had = latched_[o];
                const int before = latchPitch_[o];
                latched_[o] = true;
                latchPitch_[o] = pitch;
                hold (o, pitch, velocity, offset, out);
                if (had) drop (o, before, 0, offset, out);
            }
            else
            {
                p.holding = true;
                hold (o, pitch, velocity, offset, out);
            }
        }
        return true;
    }

    bool NoteEngine::noteOff (int channel, int note, int releaseVelocity, int offset, Sink& out)
    {
        Record& r = rec_[channel & 15][clampInt (note, 0, 127)];
        if (r.passed)       // a note-on of this key went round the engine: its release goes the same way
        {
            r.passed = false;
            r.cut = false;
            if (r.active) releaseKey (r, releaseVelocity, offset, out);
            return false;
        }
        if (r.cut) { r.cut = false; return true; }   // already switched off: nothing more to send
        if (! r.active) return false;
        releaseKey (r, releaseVelocity, offset, out);
        return true;
    }

    bool NoteEngine::polyPressure (int channel, int note, int value, int offset, Sink& out)
    {
        const Record& r = rec_[channel & 15][clampInt (note, 0, 127)];
        if (! r.active) return false;
        int sent = -1;
        for (int g = 0; g < kNumGates; ++g)
        {
            const Part& p = r.part[g];
            const int pitch = ! p.used ? -1 : (p.holding ? p.pitch : (latched_[p.output] ? latchPitch_[p.output] : -1));
            if (pitch >= 0 && pitch != sent)
                out.send (offset, 0xA0 | channelBits(), pitch, clampInt (value, 0, 127));
            sent = pitch;
        }
        return true;
    }

    bool NoteEngine::controller (int number, int value)
    {
        bool used = false;
        for (int g = 0; g < kNumGates; ++g)
            if (set_.gate[g].cvCc > 0 && set_.gate[g].cvCc == number)
            {
                cv_[g] = (float) clampInt (value, 0, 127) / 127.0f;
                used = true;
            }
        return used;
    }

    void NoteEngine::allOff (int offset, Sink& out)
    {
        releaseAll (offset, out);
        for (auto& channel : rec_)
            for (auto& r : channel)
                if (r.active)
                {
                    r.active = false;
                    r.cut = true;
                    r.part[0].used = r.part[1].used = false;
                }
    }

    void NoteEngine::releaseLatched (int offset, Sink& out)
    {
        for (int o = 0; o < kNumOutputs; ++o)
            if (latched_[o]) { latched_[o] = false; drop (o, latchPitch_[o], 0, offset, out); }
    }

    void NoteEngine::forgetKey (int channel, int note)
    {
        Record& r = rec_[channel & 15][clampInt (note, 0, 127)];
        r.cut = false;
        r.passed = true;
    }

    int NoteEngine::soundingCount() const
    {
        int n = 0;
        for (int c : noteCount_) n += c > 0 ? 1 : 0;
        return n;
    }
}
