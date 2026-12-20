// Desktop tests for load cell calibration, on a simulated three-leg platform with
// mismatched cells (one wired reversed) and realistic noise.
#include <cmath>
#include <cstdio>
#include <cstring>
#include "cells.h"
#include "platform.h"

static int fails = 0;
#define CHECK(c, ...)                                   \
  do {                                                  \
    if (!(c)) {                                         \
      fails++;                                          \
      printf("  FAIL line %d: ", __LINE__);             \
      printf(__VA_ARGS__);                              \
      printf("\n");                                     \
    } else {                                            \
      printf("  ok: ");                                 \
      printf(__VA_ARGS__);                              \
      printf("\n");                                     \
    }                                                   \
  } while (0)

static Platform plat;
static uint32_t now = 1000;

static void run(uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 12) {
    now += 12;
    cells::ingest(plat.sample(now));
  }
}
static cells::Capture capture(int slot) {
  cells::captureStart(slot);
  for (int i = 0; i < 500 && (cells::captureState() == cells::CAP_SETTLING || cells::captureState() == cells::CAP_AVERAGING); i++)
    run(12);
  return cells::captureState();
}
static float averageTotal(uint32_t ms) {
  double sum = 0;
  int n = 0;
  for (uint32_t t = 0; t < ms; t += 12) {
    now += 12;
    cells::ingest(plat.sample(now));
    sum += cells::total();
    n++;
  }
  return (float)(sum / n);
}
// Run the full procedure: empty, centre, then over legs in the given order
static cells::Result calibrate(float actualG, float enteredG, const int legOrder[3]) {
  plat.loads.clear();
  run(500);
  capture(cells::SLOT_EMPTY);
  plat.loads = { { actualG, 0, 0 } };
  run(300);
  capture(cells::SLOT_CENTRE);
  for (int i = 0; i < 3; i++) {
    float x, y;
    plat.overLeg(legOrder[i], &x, &y);
    plat.loads = { { actualG, x, y } };
    run(300);
    capture(cells::SLOT_LEG + i);
  }
  return cells::solve(enteredG);
}

int main() {
  cells::begin();
  run(500);
  CHECK(!cells::calibrated(), "starts uncalibrated");
  CHECK(cells::present() == 0x07, "all three cells present");

  // 1. A good calibration with 100 g, legs visited out of order
  {
    const int order[3] = { 1, 0, 2 };
    cells::Result r = calibrate(100, 100, order);
    CHECK(r.ok, "calibration solved (problem: %s)", r.problem ? r.problem : "none");
    CHECK(r.maxErrG < 0.1f, "placements agree to %.3f g", r.maxErrG);
    for (int i = 0; i < 3; i++)
      CHECK(fabsf(r.k[i] * plat.countsPerG[i] - 1.0f) < 0.003f, "cell %c sensitivity within 0.3%% (%.4f)", 'A' + i,
            r.k[i] * plat.countsPerG[i]);
    CHECK(cells::dominantCell(cells::SLOT_LEG) == 1 && cells::dominantCell(cells::SLOT_LEG + 1) == 0,
          "recognised which leg each placement was over");
    cells::apply(r);
    CHECK(cells::calibrated(), "calibration applied");
  }

  // 2. Weights anywhere on the platform now read correctly
  {
    std::mt19937 g(3);
    std::uniform_real_distribution<float> pos(-0.75f, 0.75f), mass(20, 600);
    float worst = 0;
    for (int i = 0; i < 20; i++) {
      float x = pos(g), y = pos(g);
      while (x * x + y * y > 0.75f * 0.75f) { x = pos(g); y = pos(g); }
      const float m = mass(g);
      plat.loads = { { m, x, y } };
      run(200);
      worst = fmaxf(worst, fabsf(averageTotal(500) - m));
    }
    CHECK(worst < 0.1f, "20 random weights in random places: worst error %.3f g", worst);
    plat.loads = { { 300, 0, 0 }, { 15, -0.3f, 0.4f }, { 250, 0.1f, -0.2f } };
    run(200);
    const float sum = averageTotal(500);
    CHECK(fabsf(sum - 565) < 0.1f, "server + coffee + water off-centre: %.2f g (565 expected)", sum);
  }

  // 3. The calibration survives a restart
  {
    cells::begin();
    plat.loads = { { 123.4f, 0.2f, 0.2f } };
    run(200);
    CHECK(cells::calibrated() && fabsf(averageTotal(500) - 123.4f) < 0.1f, "reloaded calibration reads correctly");
  }

  // 4. Mistakes are caught, not saved
  {
    const int sameLeg[3] = { 0, 0, 2 };
    cells::Result r = calibrate(100, 100, sameLeg);
    CHECK(!r.ok && r.problem && strstr(r.problem, "same leg"), "same leg twice: \"%s\"", r.problem ? r.problem : "");

    const int order[3] = { 0, 1, 2 };
    r = calibrate(100, 10, order);   // wrong weight entered
    CHECK(!r.ok && r.problem && strstr(r.problem, "check the weight"), "wrong weight entered: \"%s\"", r.problem ? r.problem : "");

    plat.stuck[2] = 15000;           // cell C wired but dead
    r = calibrate(100, 100, order);
    CHECK(!r.ok && r.problem && strstr(r.problem, "Cell C isn't responding"), "dead cell C: \"%s\"", r.problem ? r.problem : "");
    plat.stuck[2] = 0;

    plat.present = 0x03;             // cell C unplugged
    r = calibrate(100, 100, order);
    CHECK(!r.ok && r.problem && strstr(r.problem, "Cell C isn't connected"), "cell C unplugged: \"%s\"", r.problem ? r.problem : "");
    plat.present = 0x07;
  }

  // 5. Moving the weight during a capture is noticed
  {
    plat.loads = { { 100, 0, 0 } };
    run(300);
    cells::captureStart(cells::SLOT_CENTRE);
    run(1500);                        // into the averaging part
    plat.loads = { { 100, 0, 0 }, { 5, 0, 0 } };   // a nudge / something added
    run(500);
    CHECK(cells::captureState() == cells::CAP_MOVED, "a 5 g change mid-capture is flagged");
  }

  printf("\n%s (%d failures)\n", fails ? "FAILED" : "all passed", fails);
  return fails ? 1 : 0;
}
