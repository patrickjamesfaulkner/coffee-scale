// Desktop tests for the brew guidance (what the home screen says in ratio and recipe modes).
#include <cmath>
#include <cstdio>
#include <cstring>
#include "brew.h"
#include "guide.h"
#include "settings.h"

static int fails = 0;
#define CHECK(c, ...)                                   \
  do {                                                  \
    if (!(c)) {                                         \
      fails++;                                          \
      printf("  FAIL line %d: ", __LINE__);             \
      printf(__VA_ARGS__);                              \
      printf("\n");                                     \
    }                                                   \
  } while (0)

static GuideOut run(GuideIn in) {
  GuideOut o;
  guide(in, &o);
  return o;
}
static bool is(const char* a, const char* b) { return !strcmp(a, b); }

int main() {
  Recipe v60, orea;
  char err[80];
  parseRecipe("V60, 90C, 45(10):[45]:205(35):{2:20}", &v60, err, sizeof err);
  parseRecipe("Orea, 90C, 45(10):[45]:205(35):{2:00}, swirl pour", &orea, err, sizeof err);

  // --- Ratio mode: 15.2 g at 1:16.7 -> 253.8 g of water
  GuideIn in = {};
  in.mode = MODE_RATIO;
  in.ratio = 16.7f;
  in.phase = brew::WAIT_COFFEE;
  in.grams = 3.1f;
  GuideOut o = run(in);
  CHECK(is(o.pill, "RATIO 1:16.7") && is(o.caption, "ADD COFFEE") && o.bigG == 3.1f && o.ring == -1,
        "ratio, no coffee: '%s' '%s' %.1f ring %d", o.pill, o.caption, o.bigG, o.ring);
  in.phase = brew::READY;
  in.doseG = 15.2f;
  in.waterG = 0;
  o = run(in);
  CHECK(is(o.caption, "TO 254 g") && o.captionAccent && o.ring == 0 && is(o.top, "15.2 g") && o.bigG == 0,
        "ratio, ready: '%s' ring %d top '%s'", o.caption, o.ring, o.top);
  in.phase = brew::BREWING;
  in.timer = TIMER_RUNNING;
  in.waterG = 126.9f;
  o = run(in);
  CHECK(o.ring == 500 && is(o.caption, "TO 254 g"), "ratio, half way: ring %d '%s'", o.ring, o.caption);
  in.waterG = 254.1f;
  o = run(in);
  CHECK(is(o.caption, "ON TARGET") && o.ring == 1000, "ratio, on target: '%s' ring %d", o.caption, o.ring);
  in.waterG = 256.0f;
  o = run(in);
  CHECK(is(o.caption, "+2.2 g OVER"), "ratio, over: '%s'", o.caption);
  in.timer = TIMER_STOPPED;
  o = run(in);
  CHECK(is(o.caption, "1:16.8"), "ratio, finished: '%s'", o.caption);
  in.doseG = 0;
  in.timer = TIMER_RUNNING;
  o = run(in);
  CHECK(is(o.caption, "NO DOSE WEIGHED") && o.ring == -1, "ratio without a dose: '%s'", o.caption);

  // --- Recipe mode: Patrick's V60 with 16 g of coffee (pours x 16/15, times as written)
  in = {};
  in.mode = MODE_RECIPE;
  in.recipe = &v60;
  in.phase = brew::WAIT_COFFEE;
  in.grams = 0.4f;
  o = run(in);
  CHECK(is(o.pill, "V60 \xE2\x80\xA2 90\xC2\xB0" "C") && is(o.caption, "ADD COFFEE"), "recipe, no coffee: '%s' '%s'",
        o.pill, o.caption);
  in.phase = brew::READY;
  in.doseG = 16;
  o = run(in);
  CHECK(is(o.caption, "POUR TO 48 g") && is(o.top, "16.0 g"), "recipe, ready: '%s' top '%s'", o.caption, o.top);

  in.phase = brew::BREWING;
  in.timer = TIMER_RUNNING;
  struct { float t, water; const char* pill; const char* caption; int ring, pace; bool ringTime; } steps[] = {
    { 5, 20, "BLOOM", "TO 48 g", 417, 500, false },          // half way through the 10 s bloom, 20 of 48 g
    { 9.9f, 48, "BLOOM", "ON TARGET", 1000, 990, false },
    { 12, 41, "WAIT", "TO 48 g", 44, -1, true },             // bloom pour not finished: finish it first
    { 12, 46.5f, "WAIT", "NEXT 0:43", 44, -1, true },        // ...but 1.5 g short is close enough
    { 30, 48, "WAIT", "NEXT 0:25", 444, -1, true },          // 45 s wait from 0:10 to 0:55
    { 55, 48, "POUR 2 OF 2", "TO 267 g", 0, 0, false },
    { 72.5f, 157, "POUR 2 OF 2", "TO 267 g", 497, 500, false },
    { 100, 266.7f, "DRAWDOWN", "ENDS 0:40", 200, -1, true }, // drawdown from 1:30 until 2:20
    { 140, 266.7f, "OVER", "1:16.7", 1000, -1, false },     // past the end, still running
  };
  for (auto& s : steps) {
    in.elapsedMs = (uint32_t)(s.t * 1000);
    in.waterG = s.water;
    o = run(in);
    CHECK(is(o.pill, s.pill) && is(o.caption, s.caption) && abs(o.ring - s.ring) <= 2 && abs(o.pace - s.pace) <= 2 &&
              o.ringTime == s.ringTime,
          "V60 at %.1f s, %.0f g: '%s' '%s' ring %d pace %d time %d (expected '%s' '%s' %d %d %d)", s.t, s.water, o.pill,
          o.caption, o.ring, o.pace, o.ringTime, s.pill, s.caption, s.ring, s.pace, s.ringTime);
  }
  in.elapsedMs = 148000;
  o = run(in);
  CHECK(o.endS == 140 && o.over && is(o.pill, "OVER"), "8 s over: end %d, over %d, '%s'", o.endS, o.over, o.pill);
  in.timer = TIMER_STOPPED;
  o = run(in);
  CHECK(is(o.pill, "DONE") && o.over, "stopped after the end: '%s'", o.pill);
  in.elapsedMs = 80000;
  o = run(in);
  CHECK(is(o.pill, "DONE") && !o.over, "stopping the timer mid-recipe should finish ('%s')", o.pill);
  in.timer = TIMER_IDLE;
  o = run(in);
  CHECK(o.endS == -1 && !o.over, "before the brew there's no overtime");

  // Notes: the Orea's "swirl pour" applies to every pour and shows above the pill
  in.recipe = &orea;
  in.timer = TIMER_RUNNING;
  in.elapsedMs = 60000;
  in.waterG = 100;
  o = run(in);
  CHECK(is(o.top, "SWIRL POUR") && o.topAccent && is(o.pill, "POUR 2 OF 2"), "Orea note: top '%s' pill '%s'", o.top,
        o.pill);

  // Coffee already in the dripper (no dose weighed): the recipe runs as written, for 15 g
  in.recipe = &v60;
  in.doseG = 0;
  in.elapsedMs = 60000;
  o = run(in);
  CHECK(is(o.caption, "TO 250 g") && is(o.top, "15 g"), "no dose: '%s' top '%s'", o.caption, o.top);

  // A recipe with no waits or drawdown, and one written for 20 g
  Recipe kalita;
  parseRecipe("Kalita, 20g, 92C, 60(10):260(40)", &kalita, err, sizeof err);
  in.recipe = &kalita;
  in.doseG = 18;
  in.elapsedMs = 5000;
  in.waterG = 30;
  o = run(in);
  CHECK(is(o.pill, "POUR 1 OF 2") && is(o.caption, "TO 54 g"), "Kalita 1st pour: '%s' '%s'", o.pill, o.caption);
  in.elapsedMs = 30000;
  o = run(in);
  CHECK(is(o.pill, "POUR 2 OF 2") && is(o.caption, "TO 288 g"), "Kalita 2nd pour: '%s' '%s'", o.pill, o.caption);
  in.elapsedMs = 51000;
  o = run(in);
  CHECK(is(o.pill, "OVER"), "Kalita after its last pour: '%s'", o.pill);

  // Names: the full title, and what fits the scale's small labels and fonts
  Recipe named;
  parseRecipe("\"Caf\xC3\xA9 Pe\xC3\xB1" "as\", V60, 90C, 45(10):[45]:205(35):{2:20}", &named, err, sizeof err);
  char buf[64];
  recipeTitle(named, buf, sizeof buf);
  CHECK(is(buf, "Caf\xC3\xA9 Pe\xC3\xB1" "as \xE2\x80\xA2 V60 \xE2\x80\xA2 90\xC2\xB0" "C"), "full title '%s'", buf);
  recipeShortTitle(named, buf, sizeof buf);
  CHECK(is(buf, "Caf\xC3\xA9 Pe\xC3\xB1" "as"), "short title '%s'", buf);
  recipeSubtitle(named, buf, sizeof buf);
  CHECK(is(buf, "V60 \xE2\x80\xA2 90\xC2\xB0" "C"), "subtitle '%s'", buf);
  recipeShortTitle(v60, buf, sizeof buf);
  CHECK(is(buf, "V60 \xE2\x80\xA2 90\xC2\xB0" "C"), "no name: short title is the title '%s'", buf);
  recipeSubtitle(v60, buf, sizeof buf);
  CHECK(!buf[0], "no name: no subtitle");
  in = {};
  in.mode = MODE_RECIPE;
  in.recipe = &named;
  o = run(in);
  CHECK(is(o.pill, "Cafe Penas"), "the pill shows the name without accents: '%s'", o.pill);
  struct { const char* in; const char* out; } texts[] = {
    { "Caf\xC3\xA9 \xC3\x86 \xC3\x9F", "Cafe A s" },
    { "V60 \xE2\x80\xA2 90\xC2\xB0" "C", "V60 \xE2\x80\xA2 90\xC2\xB0" "C" },   // kept
    { "\xE6\x97\xA5\xE6\x9C\xAC", "??" },
    { "\xF0\x9F\x99\x82 smile", "? smile" },
    { "bad \xC3", "bad ?" },
    { "bad \x80\x80 x", "bad ?? x" },
  };
  for (auto& tc : texts) {
    screenText(tc.in, buf, sizeof buf);
    CHECK(is(buf, tc.out), "screenText('%s') = '%s', expected '%s'", tc.in, buf, tc.out);
  }
  screenText("Caf\xC3\xA9 \xE2\x80\xA2 longer", buf, 9);
  CHECK(is(buf, "Cafe \xE2\x80\xA2"), "cut short after a whole character: '%s'", buf);
  screenText("Caf\xC3\xA9 \xE2\x80\xA2 longer", buf, 8);
  CHECK(is(buf, "Cafe "), "cut short without splitting a character: '%s'", buf);
  screenText("ab \xE2\x80\xA2", buf, 6);
  CHECK(is(buf, "ab "), "a symbol that doesn't fit is left out: '%s'", buf);

  // Recipe mode with nothing saved, and scale mode's After coffee pill
  in = {};
  in.mode = MODE_RECIPE;
  o = run(in);
  CHECK(is(o.pill, "NO RECIPES"), "no recipes: '%s'", o.pill);
  in.mode = MODE_SCALE;
  in.autoTimer = AUTO_AFTER_COFFEE;
  o = run(in);
  CHECK(is(o.pill, "ADD COFFEE") && o.caption[0] == 0, "scale, after coffee: '%s'", o.pill);
  in.phase = brew::READY;
  in.doseG = 15.2f;
  o = run(in);
  CHECK(is(o.pill, "DOSE 15.2 g"), "scale, dose: '%s'", o.pill);
  in.autoTimer = AUTO_ON_POUR;
  o = run(in);
  CHECK(is(o.pill, "SCALE"), "scale, on pour: '%s'", o.pill);

  printf("\n%s (%d failures)\n", fails ? "FAILED" : "all passed", fails);
  return fails ? 1 : 0;
}
