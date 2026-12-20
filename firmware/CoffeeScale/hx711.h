// Three HX711 load cell amplifiers sharing one clock line.
// A background task on core 0 reads all three together at the HX711's data rate
// (80 readings/s with RATE high) so screen drawing on core 1 never delays a reading.
#pragma once
#include <stdint.h>

static constexpr int CELL_COUNT = 3;

struct LoadSample {
  int32_t raw[CELL_COUNT];   // signed 24-bit counts
  uint32_t ms;               // when it was read
  uint8_t present;           // bit i set = cell i is connected
  uint8_t saturated;         // bit i set = cell i is at the end of its range (overload)
};

namespace hx711 {
  void begin();
  bool read(LoadSample* s);  // next reading, if one is waiting
  uint8_t present();         // bit i set = cell i found
  void sleep();              // power the amplifiers (and load cells) down
  void wake();
}
