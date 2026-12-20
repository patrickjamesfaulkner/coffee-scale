// What the home screen says in each mode: the words, which weight to show big, and the
// ring. No LVGL or Arduino, so the guidance can be tested on the desktop.
//
//   Scale:  the weight. With the auto timer set to After coffee, the pill asks for the
//           coffee, then shows the dose.
//   Ratio:  weigh the coffee, then pour to dose x ratio. The big number is the water and
//           the ring fills towards the target.
//   Recipe: weigh the coffee, then follow the recipe, its pours scaled to the dose and its
//           times as written. Each pour shows its target; the ring fills through the pour
//           and a marker on it shows where you should be by now. Waits count down.
//           Past the recipe's end the label says OVER until the timer is stopped (DONE).
#pragma once
#include <stdint.h>
#include "recipe.h"

enum TimerPhase { TIMER_IDLE, TIMER_RUNNING, TIMER_STOPPED };

struct GuideIn {
  int mode;               // HomeMode
  int autoTimer;          // AutoTimer
  float ratio;            // ratio mode: grams of water per gram of coffee
  const Recipe* recipe;   // recipe mode (nullptr: none saved)
  int phase;              // brew::Phase
  float doseG;            // coffee weighed, 0 = none
  float grams;            // the scale's reading
  float waterG;           // water poured since the coffee
  int timer;              // TimerPhase
  uint32_t elapsedMs;     // brew time
};

struct GuideOut {
  char pill[28];          // the label at the top: the mode, the step, or what to do first
  char caption[28];       // under the weight; empty = "GRAMS" (or the flow rate while pouring)
  char top[28];           // the line above the pill; empty = the battery
  bool topAccent;         // a pour's note ("swirl"), in the accent colour
  bool captionAccent;     // an instruction, in the accent colour
  float bigG;             // the weight to show big
  int ring;               // 0-1000 round the ring, -1 = empty
  bool ringTime;          // the ring is counting time (a wait), not weight
  int pace;               // 0-1000: where you should be by now in this pour, -1 = none
  int endS;               // recipe mode: the brew time the recipe ends at, -1 = none
  bool over;              // the brew time is past endS
};

void guide(const GuideIn& in, GuideOut* out);

// "Ethiopia Guji • V60 • 90°C", or "V60 • 90°C" with no name (UTF-8)
void recipeTitle(const Recipe& r, char* buf, size_t n);
// The name on its own, or the title when there isn't one: for the scale's small labels
void recipeShortTitle(const Recipe& r, char* buf, size_t n);
// What the short title leaves out when there's a name: "V60 • 90°C" ("" without a name)
void recipeSubtitle(const Recipe& r, char* buf, size_t n);
// Text the scale's fonts can show (ASCII, • and °): accented letters lose their accents
// (Café -> Cafe), anything else becomes '?'
void screenText(const char* in, char* out, size_t n);
