// Moves waiting load cell readings through calibration and the weighing filter.
// Shared by the firmware's main loop and the desktop simulator.
#pragma once
#include "cells.h"
#include "hx711.h"
#include "scale.h"

inline void pumpReadings() {
  LoadSample s;
  while (hx711::read(&s)) {
    cells::ingest(s);
    scale::feed(cells::total(), s.ms);
  }
}
