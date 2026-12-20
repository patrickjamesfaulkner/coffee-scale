// Follows a brew on the scale: the coffee going in, then the water. It weighs the dose,
// tells when the first real pour starts (for the auto timer) and measures the water
// poured since.
//
//   Coffee: once between COFFEE_MIN_G and COFFEE_MAX_G has been added and settled,
//           that's the coffee. A dripper, server or cup is heavier and a paper filter
//           lighter, so neither counts. Spoonfuls add up, and coffee ground straight in
//           counts once it settles. More coffee added before the first pour joins the dose.
//   Water:  after the coffee, a pour that keeps adding weight for more than a second,
//           timed from when it began. If no coffee was weighed (it was already in the
//           dripper), a steady pour faster than WATER_GPS for a few seconds counts instead.
//
// Weights are the scale's tared readings; TARE doesn't lose track of the dose or the
// water. No Arduino dependencies, so it builds on the desktop for tests.
#pragma once
#include <stdint.h>

namespace brew {
  enum Phase { WAIT_COFFEE, READY, BREWING };

  void reset();                    // start over (the timer was reset)
  void tared(float gramsBefore);   // TARE was pressed, with the weight it showed just before

  // Call regularly. Returns true once, when the brew's first pour is confirmed;
  // *startMs then says when that pour began.
  bool update(uint32_t nowMs, float grams, bool stable, float flowGps, uint32_t* startMs);
  void started(float grams);       // the timer was started some other way (by hand, or "On pour")

  Phase phase();
  float doseG();                   // the coffee weighed, 0 if none
  float waterG(float grams);       // water poured since the coffee, 0 before then
}
