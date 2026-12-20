// A simulated three-leg platform for desktop tests: three load cells at 120 degrees,
// each with its own zero offset and sensitivity (one wired with its signal reversed),
// plus realistic noise. A weight's share on each leg follows from where it sits
// (barycentric coordinates of its position in the triangle of legs).
#pragma once
#include <cmath>
#include <random>
#include <vector>
#include "hx711.h"

struct Platform {
  struct Load { float grams, x, y; };       // x, y in units of the leg radius (0,0 = centre)
  float legAngle[3] = { -90, 30, 150 };     // A top, B lower right, C lower left (screen degrees)
  int32_t zero[3] = { 41234, -82110, 15000 };
  float countsPerG[3] = { 2140.0f, -1950.0f, 2310.0f };   // B is wired reversed
  float noiseG = 0.03f;                     // per cell, per reading
  uint8_t present = 0x07;
  int32_t stuck[3] = { 0, 0, 0 };           // a non-zero value pins a dead cell's reading
  std::vector<Load> loads;
  std::mt19937 rng{ 7 };
  std::normal_distribution<float> gauss{ 0.0f, 1.0f };

  void legXY(int i, float* x, float* y) const {
    *x = cosf(legAngle[i] * (float)M_PI / 180);
    *y = sinf(legAngle[i] * (float)M_PI / 180);
  }
  // Share of a load at (x, y) carried by each leg
  void shares(float x, float y, float s[3]) const {
    float px[3], py[3];
    for (int i = 0; i < 3; i++) legXY(i, &px[i], &py[i]);
    const float det = (py[1] - py[2]) * (px[0] - px[2]) + (px[2] - px[1]) * (py[0] - py[2]);
    s[0] = ((py[1] - py[2]) * (x - px[2]) + (px[2] - px[1]) * (y - py[2])) / det;
    s[1] = ((py[2] - py[0]) * (x - px[2]) + (px[0] - px[2]) * (y - py[2])) / det;
    s[2] = 1 - s[0] - s[1];
  }
  float total() const {
    float g = 0;
    for (auto& l : loads) g += l.grams;
    return g;
  }
  LoadSample sample(uint32_t ms) {
    float force[3] = { 0, 0, 0 };
    for (auto& l : loads) {
      float s[3];
      shares(l.x, l.y, s);
      for (int i = 0; i < 3; i++) force[i] += l.grams * s[i];
    }
    LoadSample out;
    out.ms = ms;
    out.present = present;
    out.saturated = 0;
    for (int i = 0; i < 3; i++) {
      if (!(present & (1 << i))) { out.raw[i] = 0; continue; }
      out.raw[i] = stuck[i] ? stuck[i]
                            : zero[i] + (int32_t)lroundf((force[i] + noiseG * gauss(rng)) * countsPerG[i]);
    }
    return out;
  }
  // A leg position slightly in from the edge, where a calibration weight would sit
  void overLeg(int i, float* x, float* y) const {
    legXY(i, x, y);
    *x *= 0.85f;
    *y *= 0.85f;
  }
};
