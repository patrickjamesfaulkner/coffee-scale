#include "scale.h"
#include <math.h>

namespace {
// Tuning
constexpr float FAST_TAU_S = 0.06f;        // follows pours closely
constexpr float SLOW_TAU_S = 0.6f;         // for telling when the weight is changing
constexpr float MOVE_G = 0.25f;            // fast and slow this far apart = weight is changing
constexpr float SNAP_G = 3.0f;             // a jump this big between readings is something being put
                                           // down or lifted off, not a pour (5 g/s is 0.06 g per reading)
constexpr uint32_t SETTLE_MS = 350;        // stay "moving" this long after the last change
constexpr float FLOW_WINDOW_S = 0.6f;      // flow rate = slope over this much history
constexpr float FLOW_TAU_S = 0.25f;
constexpr float FLOW_MIN_GPS = 0.15f;      // below this, not pouring
constexpr float ZERO_TAU_S = 2.0f;         // zero tracking: how quickly it follows drift

// Set by the readout's resolution (setResolution)
float avgTauS = 0.6f;        // settled average: becomes a moving average this long
float hysteresisG = 0.06f;   // settled display only moves for changes bigger than this
float zeroBandG = 0.3f;      // zero tracking only this close to zero

// State
float med[3];
int medCount = 0;
bool started = false;
float fast = 0, slow = 0, avg = 0, offset = 0, shown = 0, flow = 0;
uint32_t avgCount = 0;
bool isMoving = false, wantTare = false;
uint32_t lastFeedMs = 0, lastMoveMs = 0, lastUpdateMs = 0;

// History of the fast signal for the flow-rate fit
constexpr int HIST = 64;
float histG[HIST];
uint32_t histMs[HIST];
int histHead = 0, histCount = 0;

float median3(float a, float b, float c) {
  return fmaxf(fminf(a, b), fminf(fmaxf(a, b), c));
}

float settledValue() { return isMoving ? fast : avg; }

float slopeGps(uint32_t nowMs) {
  // Least-squares slope over the readings in the window
  double st = 0, sg = 0, stt = 0, stg = 0;
  int n = 0;
  for (int i = 0; i < histCount; i++) {
    const int j = (histHead - 1 - i + HIST) % HIST;
    const float age = (nowMs - histMs[j]) / 1000.0f;
    if (age > FLOW_WINDOW_S) break;
    const double t = -age, g = histG[j];
    st += t; sg += g; stt += t * t; stg += t * g; n++;
  }
  if (n < 6) return 0;
  const double den = n * stt - st * st;
  return den > 1e-9 ? (float)((n * stg - st * sg) / den) : 0.0f;
}
}  // namespace

void scale::begin() {}

void scale::setResolution(int decimals) {
  switch (decimals) {
    case 0:  avgTauS = 0.6f; hysteresisG = 0.6f;   zeroBandG = 0.3f;  break;
    case 2:  avgTauS = 1.5f; hysteresisG = 0.012f; zeroBandG = 0.05f; break;
    default: avgTauS = 0.6f; hysteresisG = 0.06f;  zeroBandG = 0.3f;  break;
  }
}

void scale::feed(float g, uint32_t ms) {
  med[medCount % 3] = g;
  medCount++;
  const float m = medCount >= 3 ? median3(med[0], med[1], med[2]) : g;   // drop single-reading spikes

  if (!started) {
    fast = slow = m;
    started = true;
    lastFeedMs = ms;
  }
  float dt = (ms - lastFeedMs) / 1000.0f;
  if (dt < 0 || dt > 0.2f) dt = 0.2f;
  lastFeedMs = ms;
  if (fabsf(m - fast) > SNAP_G) {
    // Placed or lifted: jump straight to the new weight, and forget the history so
    // the step doesn't register as a pour (which would also start the auto timer)
    fast = m;
    histCount = 0;
    flow = 0;
  } else {
    fast += (1.0f - expf(-dt / FAST_TAU_S)) * (m - fast);
  }
  slow += (1.0f - expf(-dt / SLOW_TAU_S)) * (m - slow);

  if (fabsf(fast - slow) > MOVE_G) {
    isMoving = true;
    lastMoveMs = ms;
    slow = fast;              // re-seed, so the slow filter starts from where the weight is now
    avgCount = 0;             // and the settled average starts again
  } else if (isMoving && ms - lastMoveMs > SETTLE_MS) {
    isMoving = false;
  }

  // Settled average: every reading since the weight last moved, so a new weight lands on
  // its last digit quickly; once that covers avgTauS it becomes a moving average
  avgCount++;
  avg += fmaxf(1.0f / avgCount, 1.0f - expf(-dt / avgTauS)) * (m - avg);

  histG[histHead] = fast;
  histMs[histHead] = ms;
  histHead = (histHead + 1) % HIST;
  if (histCount < HIST) histCount++;
}

void scale::update(uint32_t nowMs) {
  float dt = (nowMs - lastUpdateMs) / 1000.0f;
  if (dt < 0 || dt > 0.5f) dt = 0.5f;
  lastUpdateMs = nowMs;
  if (!started) return;

  // Flow rate: slope of the recent readings, smoothed a little; never negative
  const float slope = slopeGps(nowMs);
  flow += (1.0f - expf(-dt / FLOW_TAU_S)) * (slope - flow);

  if (wantTare && stable()) {
    tare();
    wantTare = false;
  }

  // Zero tracking: cancel slow drift near zero while settled
  const float value = settledValue() - offset;
  if (stable() && fabsf(value) < zeroBandG) offset += value * (1.0f - expf(-dt / ZERO_TAU_S));

  const float v = settledValue() - offset;
  if (isMoving || fabsf(v - shown) >= hysteresisG) shown = v;
}

float scale::grams() { return shown; }
float scale::flowGps() { return flow > FLOW_MIN_GPS ? flow : 0.0f; }
bool scale::moving() { return isMoving; }
bool scale::stable() { return started && !isMoving && fabsf(flow) < FLOW_MIN_GPS; }

void scale::tare() {
  offset = settledValue();
  shown = 0;
  flow = 0;
  histCount = 0;
}

void scale::tareWhenStable() { wantTare = true; }

void scale::clearTare() {
  offset = 0;
  shown = settledValue();
}
