#include "cells.h"
#include <Preferences.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "config.h"

namespace {
const char* NVS_NAMESPACE = "cells";
const uint16_t CAL_VERSION = 1;

// Calibration
int32_t zero[CELL_COUNT] = { 0, 0, 0 };
float k[CELL_COUNT] = { 1.0f / HX_COUNTS_PER_G, 1.0f / HX_COUNTS_PER_G, 1.0f / HX_COUNTS_PER_G };
bool isCalibrated = false;

// Latest reading
int32_t raw[CELL_COUNT] = { 0, 0, 0 };
uint8_t mask = 0, saturated = 0;
uint32_t lastMs = 0;

// Capture
constexpr uint32_t SETTLE_MS = 1200, AVERAGE_MS = 1500;
constexpr float MOVE_LIMIT_G = 1.0f;     // capture fails if the weight shifts more than this
cells::Capture capState = cells::CAP_IDLE;
int capSlot = 0;
uint32_t capStartMs = 0, capAvgStartMs = 0;
double capSum[CELL_COUNT];
uint32_t capCount = 0;
float capMin = 0, capMax = 0;
double slot[cells::SLOTS][CELL_COUNT];
bool slotOk[cells::SLOTS] = {};

float roughGrams() {   // good enough to see movement, even before calibration
  float g = 0;
  for (int i = 0; i < CELL_COUNT; i++)
    if (mask & (1 << i)) g += fabsf(k[i]) * (float)raw[i];
  return g;
}

// Solve the n x n system M x = b in place (Gaussian elimination, partial pivoting)
bool solveLinear(double M[CELL_COUNT][CELL_COUNT], double b[CELL_COUNT], int n, double x[CELL_COUNT]) {
  for (int c = 0; c < n; c++) {
    int piv = c;
    for (int r = c + 1; r < n; r++)
      if (fabs(M[r][c]) > fabs(M[piv][c])) piv = r;
    if (fabs(M[piv][c]) < 1e-12) return false;
    if (piv != c) {
      for (int j = 0; j < n; j++) { double t = M[c][j]; M[c][j] = M[piv][j]; M[piv][j] = t; }
      double t = b[c]; b[c] = b[piv]; b[piv] = t;
    }
    for (int r = c + 1; r < n; r++) {
      const double f = M[r][c] / M[c][c];
      for (int j = c; j < n; j++) M[r][j] -= f * M[c][j];
      b[r] -= f * b[c];
    }
  }
  for (int r = n - 1; r >= 0; r--) {
    double s = b[r];
    for (int j = r + 1; j < n; j++) s -= M[r][j] * x[j];
    x[r] = s / M[r][r];
  }
  return true;
}

void load() {
  Preferences prefs;
  if (!prefs.begin(NVS_NAMESPACE, true)) return;
  if (prefs.getUShort("ver", 0) == CAL_VERSION && prefs.getBytesLength("z") == sizeof zero &&
      prefs.getBytesLength("k") == sizeof k) {
    prefs.getBytes("z", zero, sizeof zero);
    prefs.getBytes("k", k, sizeof k);
    isCalibrated = true;
  }
  prefs.end();
}

void save() {
  Preferences prefs;
  if (!prefs.begin(NVS_NAMESPACE, false)) return;
  prefs.putUShort("ver", CAL_VERSION);
  prefs.putBytes("z", zero, sizeof zero);
  prefs.putBytes("k", k, sizeof k);
  prefs.end();
}
}  // namespace

void cells::begin() { load(); }

void cells::ingest(const LoadSample& s) {
  memcpy(raw, s.raw, sizeof raw);
  mask = s.present;
  saturated = s.saturated;
  lastMs = s.ms;

  switch (capState) {
    case CAP_SETTLING:
      if (s.ms - capStartMs >= SETTLE_MS) {
        capState = CAP_AVERAGING;
        capAvgStartMs = s.ms;
        memset(capSum, 0, sizeof capSum);
        capCount = 0;
        capMin = capMax = roughGrams();
      }
      break;
    case CAP_AVERAGING: {
      const float g = roughGrams();
      if (g < capMin) capMin = g;
      if (g > capMax) capMax = g;
      if (capMax - capMin > MOVE_LIMIT_G) {
        capState = CAP_MOVED;
        break;
      }
      for (int i = 0; i < CELL_COUNT; i++) capSum[i] += raw[i];
      capCount++;
      if (s.ms - capAvgStartMs >= AVERAGE_MS && capCount > 0) {
        for (int i = 0; i < CELL_COUNT; i++) slot[capSlot][i] = capSum[i] / capCount;
        slotOk[capSlot] = true;
        capState = CAP_DONE;
      }
      break;
    }
    default:
      break;
  }
}

float cells::cell(int i) {
  if (i < 0 || i >= CELL_COUNT || !(mask & (1 << i))) return 0;
  return k[i] * (float)(raw[i] - zero[i]);
}

float cells::total() {
  float g = 0;
  for (int i = 0; i < CELL_COUNT; i++) g += cell(i);
  return g;
}

uint8_t cells::present() { return mask; }
bool cells::overloaded() { return saturated != 0; }
bool cells::calibrated() { return isCalibrated; }

void cells::captureStart(int s) {
  if (s < 0 || s >= SLOTS) return;
  capSlot = s;
  slotOk[s] = false;
  if (s == SLOT_EMPTY)
    for (int i = 0; i < SLOTS; i++) slotOk[i] = false;   // starting over
  capStartMs = lastMs;
  capState = CAP_SETTLING;
}

cells::Capture cells::captureState() { return capState; }

float cells::captureProgress() {
  switch (capState) {
    case CAP_SETTLING:  return 0.4f * fminf(1.0f, (lastMs - capStartMs) / (float)SETTLE_MS);
    case CAP_AVERAGING: return 0.4f + 0.6f * fminf(1.0f, (lastMs - capAvgStartMs) / (float)AVERAGE_MS);
    case CAP_DONE:      return 1.0f;
    default:            return 0.0f;
  }
}

// Share of the centre load each cell takes in this capture: over a leg, that leg's
// cell takes far more than its centre share. Works whatever the cells' sensitivities.
static int dominantOf(const double* now) {
  if (!slotOk[cells::SLOT_EMPTY] || !slotOk[cells::SLOT_CENTRE]) return -1;
  int best = -1;
  double bestRatio = 0;
  for (int i = 0; i < CELL_COUNT; i++) {
    if (!(mask & (1 << i))) continue;
    const double centre = slot[cells::SLOT_CENTRE][i] - slot[cells::SLOT_EMPTY][i];
    if (fabs(centre) < 1) continue;
    const double ratio = (now[i] - slot[cells::SLOT_EMPTY][i]) / centre;
    if (best < 0 || ratio > bestRatio) { best = i; bestRatio = ratio; }
  }
  return best;
}

int cells::dominantCell(int s) {
  if (s < SLOT_LEG || s >= SLOTS || !slotOk[s]) return -1;
  return dominantOf(slot[s]);
}

int cells::liveDominant() {
  double now[CELL_COUNT];
  for (int i = 0; i < CELL_COUNT; i++) now[i] = raw[i];
  return dominantOf(now);
}

cells::Result cells::solve(float weightG) {
  Result r = {};
  r.ok = false;
  for (int i = 0; i < CELL_COUNT; i++) r.k[i] = 0;
  for (int s = 0; s < SLOTS; s++)
    if (!slotOk[s]) { r.problem = "Not all steps done"; return r; }

  // All three cells are needed: the platform rests on all three legs
  for (int i = 0; i < CELL_COUNT; i++) {
    if (!(mask & (1 << i))) {
      static char msg[40];
      snprintf(msg, sizeof msg, "Cell %c isn't connected", 'A' + i);
      r.problem = msg;
      return r;
    }
  }
  const int n = CELL_COUNT;
  double A[4][CELL_COUNT];
  for (int p = 0; p < 4; p++)
    for (int i = 0; i < n; i++) A[p][i] = slot[SLOT_CENTRE + p][i] - slot[SLOT_EMPTY][i];

  // Every cell must feel the weight somewhere
  const double expect = weightG * HX_COUNTS_PER_G;   // roughly what one cell sees carrying the full weight
  for (int i = 0; i < n; i++) {
    double most = 0;
    for (int p = 0; p < 4; p++) most = fmax(most, fabs(A[p][i]));
    if (most < 0.1 * expect) {
      static char msg[40];
      snprintf(msg, sizeof msg, "Cell %c isn't responding", 'A' + i);
      r.problem = msg;
      return r;
    }
  }

  // The three leg placements must be over three different legs
  const int d0 = dominantCell(SLOT_LEG), d1 = dominantCell(SLOT_LEG + 1), d2 = dominantCell(SLOT_LEG + 2);
  if (d0 < 0 || d0 == d1 || d0 == d2 || d1 == d2) { r.problem = "Two placements were over the same leg"; return r; }

  // Least squares: (A^T A) x = A^T w
  double M[CELL_COUNT][CELL_COUNT] = {}, b[CELL_COUNT] = {}, x[CELL_COUNT] = {};
  for (int i = 0; i < n; i++) {
    for (int j = 0; j < n; j++)
      for (int p = 0; p < 4; p++) M[i][j] += A[p][i] * A[p][j];
    for (int p = 0; p < 4; p++) b[i] += A[p][i] * weightG;
  }
  if (!solveLinear(M, b, n, x)) { r.problem = "Placements too similar, try again"; return r; }
  for (int i = 0; i < n; i++) r.k[i] = (float)x[i];

  // Sanity: sensitivities should be in the right ballpark for 1 kg cells
  for (int i = 0; i < n; i++) {
    const double ratio = fabs(x[i]) * HX_COUNTS_PER_G;
    if (ratio < 0.2 || ratio > 5) {
      static char msg[48];
      snprintf(msg, sizeof msg, "Cell %c looks wrong: check the weight", 'A' + i);
      r.problem = msg;
      return r;
    }
  }

  r.maxErrG = 0;
  for (int p = 0; p < 4; p++) {
    double g = 0;
    for (int i = 0; i < n; i++) g += x[i] * A[p][i];
    r.placedG[p] = (float)g;
    r.maxErrG = fmaxf(r.maxErrG, fabsf((float)g - weightG));
  }
  if (r.maxErrG > fmaxf(0.5f, weightG * 0.01f)) { r.problem = "Readings disagree, try again"; return r; }
  r.ok = true;
  r.problem = nullptr;
  return r;
}

void cells::apply(const Result& r) {
  if (!r.ok) return;
  for (int i = 0; i < CELL_COUNT; i++) {
    k[i] = r.k[i];
    zero[i] = (int32_t)lround(slot[SLOT_EMPTY][i]);
  }
  isCalibrated = true;
  save();
}
