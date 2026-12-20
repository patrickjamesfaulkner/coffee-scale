// Weighing: adaptive smoothing, tare, flow rate.
// Readings (grams, about 80 a second) arrive through feed(), from the load cells or
// the desktop simulator. No Arduino dependencies, so it builds on the desktop for tests.
//
// Two smoothed versions of the signal run side by side: a fast one (60 ms) and a slow
// one (0.6 s). While they disagree the weight is changing, and the display follows the
// fast one so pours feel immediate. Once they agree the display shows the average of
// everything since the weight stopped moving, which holds the last digit steady.
#pragma once
#include <stdint.h>

namespace scale {
  void begin();
  void feed(float grams, uint32_t ms);   // one reading (all load cells added up)
  void update(uint32_t nowMs);           // call every loop
  void setResolution(int decimals);      // the readout's last digit: 0 = 1 g, 1 = 0.1 g, 2 = 0.01 g

  float grams();                         // tared weight for display
  float flowGps();                       // pour rate, grams per second (0 when not pouring)
  bool moving();                         // weight is changing
  bool stable();                         // settled and steady
  void tare();
  void tareWhenStable();                 // zero at the next settled moment (used at power-up)
  void clearTare();                      // after calibration: the load cells' own zero is exact
}
