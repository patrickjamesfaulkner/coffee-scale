// Load cells: raw counts -> grams, and calibration.
//
// Each cell i reads   grams_i = k_i * (raw_i - zero_i)   and the weight is the sum.
// Calibration captures the empty platform, then a known weight in the centre and over
// each leg in turn, and fits k_i by least squares. Because every cell gets its own
// sensitivity, the cells don't need to be matched, and a cell wired with its signal
// wires swapped simply gets a negative k.
// No Arduino dependencies, so it builds on the desktop for tests.
#pragma once
#include <stdint.h>
#include "hx711.h"

namespace cells {
  void begin();                        // load the saved calibration
  void ingest(const LoadSample& s);    // feed every reading
  float total();                       // grams on the platform (before tare)
  float cell(int i);                   // grams carried by cell i
  uint8_t present();                   // bit i set = cell i connected
  bool overloaded();
  bool calibrated();

  // --- Calibration ---------------------------------------------------------
  static constexpr int SLOT_EMPTY = 0, SLOT_CENTRE = 1, SLOT_LEG = 2, SLOTS = 5;   // legs: 2, 3, 4
  enum Capture { CAP_IDLE, CAP_SETTLING, CAP_AVERAGING, CAP_DONE, CAP_MOVED };

  void captureStart(int slot);         // wait for it to settle, then average for a moment
  Capture captureState();
  float captureProgress();             // 0..1
  int dominantCell(int slot);          // which cell carries most of a leg capture (-1 unknown)
  int liveDominant();                  // same, for the weight as it sits right now

  struct Result {
    bool ok;
    float k[CELL_COUNT];
    float placedG[4];                  // what centre and the three legs would read with these k
    float maxErrG;                     // worst of those against the weight
    const char* problem;               // why it failed, for the screen
  };
  Result solve(float weightG);         // from the captured slots; doesn't change anything
  void apply(const Result& r);         // use it and save it
}
