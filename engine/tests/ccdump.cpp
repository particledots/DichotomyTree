// Prints the engine's real MIDI stream, for the mapper test: "sample channel cc value" per CC, and
// "note sample channel pitch velocity" per note (velocity 0 = note-off). Plays a fixed run of overlapping triggers,
// with Toggle and Latch switching between phases, and ends with everything released.
// Usage: dichotomy_ccdump [triggers] [out channel] [send as: 0 Note, 1 CC, 2 Both]

#include "dichotomy/Engine.h"

#include <cstdio>
#include <cstdlib>

using namespace dichotomy;

struct Printer : Sink
{
    long long now = 0;
    void send (int, int status, int d1, int d2) override
    {
        const int type = status & 0xf0, channel = (status & 15) + 1;
        if (type == 0xB0) std::printf ("%lld %d %d %d\n", now, channel, d1, d2);
        else std::printf ("note %lld %d %d %d\n", now, channel, d1, type == 0x90 ? d2 : 0);
    }
};

int main (int argc, char** argv)
{
    const int triggers = argc > 1 ? std::atoi (argv[1]) : 2000;
    const int channel = argc > 2 ? std::atoi (argv[2]) : kDefaultChannel;
    const int sendAs = argc > 3 ? std::atoi (argv[3]) : sendCc;
    NoteEngine e;
    e.setSeed (5);
    Settings s;
    s.channel = channel;
    s.sendAs = sendAs;
    Printer p;
    e.setSettings (s, 0, p);
    for (int i = 0; i < triggers; ++i)
    {
        const int phase = i / 100;
        s.gate[0].toggle = (phase & 1) != 0;
        s.gate[1].latch = (phase & 2) != 0;
        e.setSettings (s, 0, p);
        p.now = i * 1000LL;
        e.noteOn (0, 60 + i % 3, 100, 0, p);
        p.now += 700;
        e.noteOff (0, 60 + (i + 2) % 3, 0, 0, p);
    }
    p.now += 1000;
    e.allOff (0, p);
    std::printf ("on-at-end %d\n", e.soundingCount());
    return 0;
}
