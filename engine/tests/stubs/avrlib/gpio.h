// Stand-in for the chip's pins: each pin is a stored level the test reads and writes.
#pragma once
#include <cstdint>

enum { DIGITAL_INPUT = 0, DIGITAL_OUTPUT = 1 };
inline uint8_t TCCR1A = 0, TCCR1B = 0;
inline uint16_t TCNT1 = 0;

namespace avrlib
{
    struct PortB {}; struct PortC {}; struct PortD {};

    template <typename Port, uint8_t bit>
    struct Gpio
    {
        static inline bool level = false;
        static void set_mode (int) {}
        static void High() { level = true; }
        static void Low()  { level = false; }
        static bool value() { return level; }
    };
}
