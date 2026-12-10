// Stand-in for the chip's settings memory. The firmware stores its Toggle and Latch bits inverted.
#pragma once
#include <cstdint>
inline uint8_t testStoredModes = 0;
inline uint8_t eeprom_read_byte (const uint8_t*) { return (uint8_t) ~testStoredModes; }
inline void eeprom_write_byte (uint8_t*, uint8_t) {}
