#include "brew.h"
#include <math.h>
#include "config.h"

namespace {
constexpr uint32_t SETTLE_MS = 1500;        // the weight must sit still this long to count as settled
constexpr float CHANGE_G = 1.0f;            // settled changes smaller than this are ignored
constexpr float FILTER_MAX_G = 3.0f;        // a settled addition lighter than this is a paper filter

// After the coffee, a pour is: flowing faster than POUR_GPS for POUR_CONFIRM_MS, adding
// at least POUR_MIN_G, and still adding weight over the last RISE_WINDOW_MS (a spoonful
// of coffee briefly looks like a pour, but stops rising as it lands).
constexpr float POUR_GPS = 1.0f;
constexpr uint32_t POUR_CONFIRM_MS = 1500;
constexpr float POUR_MIN_G = 3.0f;
constexpr uint32_t RISE_WINDOW_MS = 400;

// With no coffee weighed, only a steady pour counts as water: faster than WATER_GPS for
// WATER_CONFIRM_MS and still going (coffee tipped in is over quicker; grinding is slower).
constexpr float WATER_GPS = 3.0f;
constexpr uint32_t WATER_CONFIRM_MS = 2500;
constexpr float WATER_MIN_G = 8.0f;

brew::Phase st = brew::WAIT_COFFEE;
bool haveBase = false;
float base = 0;          // waiting: weight before the coffee; ready: after it; brewing: before the water
float lastSettled = 0;
float dose = 0;
bool wasStable = false, flowing = false, pouring = false;
uint32_t stableSince = 0, flowSince = 0, pourSince = 0;

// Recent weights while flowing (update() runs every 50 ms or so)
constexpr int HIST = 16;
struct Mark { uint32_t ms; float g; };
Mark hist[HIST];
int histHead = 0, histCount = 0;

// The weight about RISE_WINDOW_MS ago, or NAN if the flow is younger than that
float weightAgo(uint32_t nowMs) {
  for (int i = 0; i < histCount; i++) {
    const Mark& m = hist[(histHead - 1 - i + HIST) % HIST];
    if (nowMs - m.ms >= RISE_WINDOW_MS) return m.g;
  }
  return NAN;
}

bool coffeeSized(float g) { return g >= COFFEE_MIN_G && g <= COFFEE_MAX_G; }

// A settled change: is it coffee, more coffee, or something put down or lifted off?
void settledChange(float g) {
  const float step = g - lastSettled;
  if (fabsf(step) < CHANGE_G) return;
  lastSettled = g;
  if (st == brew::READY) {
    if (step > 0) {
      dose += step;            // more coffee, added without a pour
    } else {
      st = brew::WAIT_COFFEE;  // something lifted off: start again
      dose = 0;
    }
    base = g;
    return;
  }
  if (step < 0 || step > COFFEE_MAX_G) base = g;   // lifted off, or a dripper, server or cup put down
  else if (step < FILTER_MAX_G) base += step;      // a paper filter
  if (coffeeSized(g - base)) {                     // (spoonfuls add up until they're enough)
    dose = g - base;
    st = brew::READY;
    base = g;
  }
}
}  // namespace

void brew::reset() {
  st = WAIT_COFFEE;
  haveBase = false;
  dose = 0;
  wasStable = flowing = pouring = false;
}

void brew::tared(float gramsBefore) {
  // "Add coffee, tare, pour" can be quicker than the coffee takes to count as settled
  if (st == WAIT_COFFEE && haveBase && coffeeSized(gramsBefore - base)) {
    dose = gramsBefore - base;
    st = READY;
    base = lastSettled = gramsBefore;
  }
  // Every reading from now on is gramsBefore lower
  base -= gramsBefore;
  lastSettled -= gramsBefore;
  for (int i = 0; i < histCount; i++) hist[i].g -= gramsBefore;
}

bool brew::update(uint32_t nowMs, float g, bool stable, float flowGps, uint32_t* startMs) {
  if (st == BREWING) return false;

  if (!stable) wasStable = false;
  else if (!wasStable) {
    wasStable = true;
    stableSince = nowMs;
  }
  if (stable && !haveBase) {       // the weight before anything is added
    base = lastSettled = g;
    haveBase = true;
  }
  if (wasStable && nowMs - stableSince >= SETTLE_MS) {
    flowing = pouring = false;
    settledChange(g);
    return false;
  }
  if (!haveBase) return false;

  // Flowing: is it the water?
  if (flowGps <= 0) {              // (the scale reports 0 when nothing is flowing)
    flowing = pouring = false;
    return false;
  }
  if (!flowing) {
    flowing = true;
    flowSince = nowMs;
    histCount = 0;
  }
  hist[histHead] = { nowMs, g };
  histHead = (histHead + 1) % HIST;
  if (histCount < HIST) histCount++;

  const bool ready = st == READY;
  const float rate = ready ? POUR_GPS : WATER_GPS;
  if (flowGps <= rate) {
    pouring = false;
    return false;
  }
  if (!pouring) {
    pouring = true;
    pourSince = nowMs;
  }
  const float from = ready ? base : lastSettled;
  if (nowMs - pourSince < (ready ? POUR_CONFIRM_MS : WATER_CONFIRM_MS)) return false;
  if (g - from < (ready ? POUR_MIN_G : WATER_MIN_G)) return false;
  const float before = weightAgo(nowMs);
  if (isnan(before) || g - before < rate * RISE_WINDOW_MS / 1000.0f) return false;

  if (!ready) dose = 0;            // brewing without a weighed dose
  base = from;
  st = BREWING;
  *startMs = flowSince;
  return true;
}

void brew::started(float g) {
  if (st == BREWING) return;
  if (st == WAIT_COFFEE) {
    dose = 0;
    base = haveBase ? lastSettled : g;   // the weight before the pour, if it has settled
  }
  st = BREWING;
}

brew::Phase brew::phase() { return st; }
float brew::doseG() { return st == WAIT_COFFEE ? 0.0f : dose; }
float brew::waterG(float g) { return st == WAIT_COFFEE ? 0.0f : g - base; }
