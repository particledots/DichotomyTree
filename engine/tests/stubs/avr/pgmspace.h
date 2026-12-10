// Stand-in for the chip's program memory: on a computer it is ordinary memory.
#pragma once
#include <cstdint>
typedef uint16_t prog_uint16_t;
#define PROGMEM
inline uint16_t pgm_read_word (const uint16_t* p) { return *p; }
