// Stand-in for the chip's knob reader. ready() is called once at the top of every pass of the firmware's main loop,
// so it is where the test takes its turn.
#pragma once
#include <cstdint>

enum { ADC_DEFAULT = 0, ADC_LEFT_ALIGNED = 1 };

namespace avrlib
{
    void testStep();                   // the test's turn (firmware_test.cpp)
    uint8_t testReading (uint8_t channel);

    struct Adc
    {
        uint8_t channel = 0;
        void Init() {}
        void set_reference (int) {}
        void set_alignment (int) {}
        void StartConversion (uint8_t c) { channel = c; }
        bool ready() { testStep(); return true; }
        uint8_t ReadOut8() { return testReading (channel); }
    };
}
