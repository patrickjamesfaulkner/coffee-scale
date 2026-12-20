// Desktop tests for the weighing filter, with synthetic load cell readings:
// 80 readings a second and the noise you'd expect from three cells on HX711s.
#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include "scale.h"

static int fails = 0;
#define CHECK(c, ...)                                   \
  do {                                                  \
    if (!(c)) {                                         \
      fails++;                                          \
      printf("  FAIL line %d: ", __LINE__);             \
      printf(__VA_ARGS__);                              \
      printf("\n");                                     \
    } else if (verbose) {                               \
      printf("  ok: ");                                 \
      printf(__VA_ARGS__);                              \
      printf("\n");                                     \
    }                                                   \
  } while (0)
static bool verbose = true;

static constexpr float NOISE_G = 0.05f;   // per reading, total of three cells
static std::mt19937 rng(42);
static std::normal_distribution<float> gauss(0.0f, 1.0f);
static uint32_t now = 0;
static float shownRounded() { return roundf(scale::grams() * 10) / 10; }

// Feed readings for `ms` milliseconds; trueG(t) gives the real weight at time t (seconds)
static void run(uint32_t ms, const std::function<float(float)>& trueG, float noise = NOISE_G,
                const std::function<void()>& each = nullptr) {
  for (uint32_t t = 0; t < ms; t += 12) {
    now += 12;
    scale::feed(trueG(now / 1000.0f) + noise * gauss(rng), now);
    scale::update(now);
    if (each) each();
  }
}

int main() {
  auto zero = [](float) { return 0.0f; };
  run(3000, zero);
  scale::tare();
  run(1000, zero);

  // 1. At rest: steady last digit
  {
    int changes = 0;
    float last = shownRounded(), worst = 0;
    run(30000, zero, NOISE_G, [&] {
      const float s = shownRounded();
      if (s != last) changes++;
      last = s;
      worst = fmaxf(worst, fabsf(scale::grams()));
    });
    CHECK(changes <= 2, "at rest the display changed %d times in 30 s", changes);
    CHECK(worst <= 0.1f, "at rest it wandered up to %.2f g", worst);
  }

  // 2. Put 100 g down: quick to get close, then steady
  {
    const float t0 = now / 1000.0f;
    float tClose = -1, tSteady = -1;
    run(3000, [&](float t) { return t >= t0 ? 100.0f : 0.0f; }, NOISE_G, [&] {
      const float el = now / 1000.0f - t0;
      if (tClose < 0 && fabsf(scale::grams() - 100) <= 0.3f) tClose = el;
      if (tSteady < 0 && scale::stable() && fabsf(shownRounded() - 100) <= 0.1f) tSteady = el;
    });
    CHECK(tClose >= 0 && tClose <= 0.35f, "100 g step: within 0.3 g after %.2f s", tClose);
    CHECK(tSteady >= 0 && tSteady <= 1.5f, "100 g step: settled at 100.0 after %.2f s", tSteady);
    int changes = 0;
    float last = shownRounded();
    run(10000, [](float) { return 100.0f; }, NOISE_G, [&] {
      if (shownRounded() != last) changes++;
      last = shownRounded();
    });
    CHECK(changes <= 2 && fabsf(last - 100) <= 0.1f, "100 g resting: %d changes, showing %.1f", changes, last);
  }

  // 3. Pour at 5 g/s for 10 s: small lag, accurate flow rate
  {
    scale::tare();
    run(1000, [](float) { return 100.0f; });
    const float t0 = now / 1000.0f;
    auto pour = [&](float t) { return 100.0f + 5.0f * fminf(fmaxf(t - t0, 0.0f), 10.0f); };
    float worstLag = 0, flowAt2s = -1;
    run(10000, pour, NOISE_G, [&] {
      const float el = now / 1000.0f - t0;
      if (el > 0.5f) worstLag = fmaxf(worstLag, (pour(now / 1000.0f) - 100.0f) - scale::grams());
      if (flowAt2s < 0 && el >= 2.0f) flowAt2s = scale::flowGps();
    });
    CHECK(worstLag <= 0.6f, "pouring 5 g/s: display lags by up to %.2f g", worstLag);
    CHECK(fabsf(flowAt2s - 5.0f) <= 0.4f, "pouring 5 g/s: flow rate reads %.2f g/s", flowAt2s);
    float tFlowStop = -1;
    const float tEnd = now / 1000.0f;
    run(3000, pour, NOISE_G, [&] {
      if (tFlowStop < 0 && scale::flowGps() == 0) tFlowStop = now / 1000.0f - tEnd;
    });
    CHECK(tFlowStop >= 0 && tFlowStop <= 1.5f, "flow rate dropped to 0 after %.2f s", tFlowStop);
    CHECK(fabsf(shownRounded() - 50.0f) <= 0.1f, "after the pour it shows %.1f, expected 50.0", shownRounded());
  }

  // 4. A single wild reading doesn't show
  {
    scale::tare();
    run(1000, [](float) { return 150.0f; });
    const float before = scale::grams();
    bool spiked = false;
    float worst = 0;
    run(2000, [&](float) {
      if (!spiked) { spiked = true; return 200.0f; }
      return 150.0f;
    }, NOISE_G, [&] { worst = fmaxf(worst, fabsf(scale::grams() - before)); });
    CHECK(worst <= 0.1f, "a 50 g single-reading spike moved the display by %.2f g", worst);
  }

  // 5. A bump (hand brushing the platform) settles back
  {
    const float before = shownRounded();
    run(1000, [](float) { return 150.0f; }, 0.4f);   // a second of rough readings
    float tBack = -1;
    const float t0 = now / 1000.0f;
    run(3000, [](float) { return 150.0f; }, NOISE_G, [&] {
      if (tBack < 0 && scale::stable() && fabsf(shownRounded() - before) <= 0.1f) tBack = now / 1000.0f - t0;
    });
    CHECK(tBack >= 0 && tBack <= 2.0f, "after a bump it was back on %.1f in %.2f s", before, tBack);
  }

  // 6. Slow drift near zero (load cell creep, warming) is tracked out
  {
    run(500, [](float) { return 0.0f; });
    scale::tare();
    const float t0 = now / 1000.0f;
    float worst = 0;
    run(60000, [&](float t) { return 0.25f * (t - t0) / 60.0f; }, NOISE_G,
        [&] { worst = fmaxf(worst, fabsf(shownRounded())); });
    CHECK(worst <= 0.1f, "0.25 g of drift over a minute showed up to %.1f g", worst);
  }

  // 7. Taking the cup off goes back to zero promptly
  {
    run(500, [](float) { return 0.0f; });
    scale::tare();
    run(2000, [](float) { return 300.0f; });
    const float t0 = now / 1000.0f;
    float tZero = -1;
    run(2000, [](float) { return 0.0f; }, NOISE_G, [&] {
      if (tZero < 0 && fabsf(scale::grams()) <= 0.3f) tZero = now / 1000.0f - t0;
    });
    CHECK(tZero >= 0 && tZero <= 0.35f, "lifting 300 g off: near zero after %.2f s", tZero);
  }

  // 8. Readout to 0.01 g: steady at rest, lands on the right hundredths quickly, tracks drift
  {
    scale::setResolution(2);
    auto r2 = [] { return roundf(scale::grams() * 100) / 100; };
    run(1000, zero);
    scale::tare();
    run(1000, zero);
    int changes = 0;
    float last = r2(), worst = 0;
    run(30000, zero, NOISE_G, [&] {
      if (r2() != last) changes++;
      last = r2();
      worst = fmaxf(worst, fabsf(scale::grams()));
    });
    CHECK(changes <= 6, "0.01 g at rest: the display changed %d times in 30 s", changes);
    CHECK(worst <= 0.02f, "0.01 g at rest: it wandered up to %.3f g", worst);

    const float t0 = now / 1000.0f;
    float tSteady = -1;
    run(4000, [&](float t) { return t >= t0 ? 18.0f : 0.0f; }, NOISE_G, [&] {
      if (tSteady < 0 && scale::stable() && fabsf(r2() - 18.0f) <= 0.011f) tSteady = now / 1000.0f - t0;
    });
    CHECK(tSteady >= 0 && tSteady <= 1.5f, "0.01 g: 18 g step within 0.01 g after %.2f s", tSteady);
    changes = 0;
    last = r2();
    float worstErr = 0;
    run(10000, [](float) { return 18.0f; }, NOISE_G, [&] {
      if (r2() != last) changes++;
      last = r2();
      worstErr = fmaxf(worstErr, fabsf(r2() - 18.0f));
    });
    CHECK(changes <= 3 && worstErr <= 0.02f, "0.01 g: 18 g resting: %d changes, up to %.2f g out", changes, worstErr);

    run(1000, zero);
    scale::tare();
    const float t1 = now / 1000.0f;
    worst = 0;
    run(60000, [&](float t) { return 0.25f * (t - t1) / 60.0f; }, NOISE_G, [&] { worst = fmaxf(worst, fabsf(r2())); });
    CHECK(worst <= 0.02f, "0.01 g: 0.25 g of drift over a minute showed up to %.2f g", worst);
    scale::setResolution(1);
  }

  // 9. Whole grams: a weight sitting right on a half gram doesn't flicker between two numbers
  {
    scale::setResolution(0);
    run(1000, zero);
    scale::tare();
    run(2000, [](float) { return 17.5f; });
    auto r0 = [] { return roundf(scale::grams()); };
    int changes = 0;
    float last = r0();
    run(30000, [](float) { return 17.5f; }, NOISE_G, [&] {
      if (r0() != last) changes++;
      last = r0();
    });
    CHECK(changes == 0 && (last == 17 || last == 18), "1 g: 17.5 g changed %d times, showing %.0f", changes, last);
    scale::setResolution(1);
  }

  printf("\n%s (%d failures)\n", fails ? "FAILED" : "all passed", fails);
  return fails ? 1 : 0;
}
