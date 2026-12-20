// Desktop tests for the brew recipe parser.
//   c++ -std=c++17 -I.. recipe_test.cpp ../recipe.cpp -o recipe_test && ./recipe_test
#include <cmath>
#include <cstdio>
#include <cstring>
#include "recipe.h"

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

static const char* kindName(StepKind k) {
  return k == STEP_POUR ? "Pour" : k == STEP_WAIT ? "Wait" : "Drawdown";
}

static void mmss(char* b, unsigned s) { snprintf(b, 8, "%u:%02u", s / 60, s % 60); }

static bool show(const char* code, Recipe& r) {
  char err[80];
  printf("\n%s\n", code);
  if (!parseRecipe(code, &r, err, sizeof err)) {
    printf("  -> error: %s\n", err);
    return false;
  }
  printf("  name '%s', brewer '%s'", r.name, r.brewer);
  if (r.temp > 0) printf(", %.0f%c", r.temp, r.tempUnit);
  if (r.doseG > 0) printf(", dose %.1f g", r.doseG);
  printf(", water %.0f g", recipeWater(r));
  if (r.notes[0]) printf(", notes '%s'", r.notes);
  printf("\n");
  PlanStep plan[RECIPE_MAX_STEPS];
  const int n = planRecipe(r, plan, RECIPE_MAX_STEPS);
  for (int i = 0; i < n; i++) {
    char a[8], b[8];
    mmss(a, plan[i].start);
    mmss(b, plan[i].end);
    printf("  %-9s %s-%s", kindName(plan[i].kind), a, b);
    if (plan[i].kind == STEP_POUR) printf("  +%.0f g -> %.0f g total", plan[i].toG - plan[i].fromG, plan[i].toG);
    if (plan[i].note) printf("  [%s]", plan[i].note);
    printf("\n");
  }
  return true;
}

int main() {
  Recipe r;
  PlanStep p[RECIPE_MAX_STEPS];

  // Patrick's examples
  CHECK(show("V60, 90C, 45(10):[45]:205(35):{2:20}", r), "example 1 didn't parse");
  CHECK(!strcmp(r.brewer, "V60") && r.temp == 90 && r.tempUnit == 'C' && r.count == 4, "example 1 header/steps");
  CHECK(recipeWater(r) == 250, "example 1 water %.0f", recipeWater(r));
  int n = planRecipe(r, p, RECIPE_MAX_STEPS);
  CHECK(n == 4 && p[1].start == 10 && p[2].start == 55 && p[2].end == 90 && p[3].end == 140, "example 1 timeline");

  CHECK(show("Orea, 90C 45(10):[45]:205(35):{2:00], swirl pour", r), "example 2 didn't parse");
  CHECK(!strcmp(r.brewer, "Orea") && !strcmp(r.notes, "swirl pour") && r.count == 4, "example 2 header/notes");
  n = planRecipe(r, p, RECIPE_MAX_STEPS);
  CHECK(p[3].end == 120, "example 2 drawdown end %u", p[3].end);

  // Dose scaling: 16 g of beans on a 15 g recipe -> pours x 16/15, times unchanged
  parseRecipe("V60, 90C, 45(10):[45]:205(35):{2:20}", &r, nullptr, 0);
  CHECK(fabsf(recipeRatio(r) - 16.667f) < 0.01f, "ratio %.3f", recipeRatio(r));
  n = planRecipe(r, p, RECIPE_MAX_STEPS, 16.0f);
  CHECK(fabsf(p[0].toG - 48.0f) < 0.01f && fabsf(p[2].toG - 266.67f) < 0.01f, "scaled pours %.2f / %.2f", p[0].toG, p[2].toG);
  CHECK(p[2].start == 55 && p[3].end == 140, "scaling changed the timings");
  printf("\n16 g of beans on the V60 recipe: bloom to %.1f g, then to %.1f g (1:%.1f)\n", p[0].toG, p[2].toG, p[2].toG / 16.0f);
  parseRecipe("Kalita, 20g, 92C, 60(10):[30]:260(40)", &r, nullptr, 0);
  n = planRecipe(r, p, RECIPE_MAX_STEPS, 18.0f);
  CHECK(fabsf(p[2].toG - 288.0f) < 0.01f, "recipe written for 20 g scaled to 18 g: %.2f", p[2].toG);

  // Variations the parser should cope with
  CHECK(show("Kalita Wave 92°C 15g 30(10):[30]:70(15):[10]:80(15):70(15 static):{3:00}", r), "variant didn't parse");
  CHECK(!strcmp(r.brewer, "Kalita Wave") && r.temp == 92 && r.doseG == 15 && recipeWater(r) == 250, "variant header");
  CHECK(!strcmp(r.steps[5].note, "static"), "per-pour note '%s'", r.steps[5].note);
  CHECK(show("V60 90C 45(10):[1:05]:205(35):{2:20} static", r), "no commas didn't parse");
  CHECK(r.steps[1].seconds == 65 && !strcmp(r.notes, "static"), "m:ss wait / notes");
  CHECK(show("Switch, 194F, 50(10):200(40)", r), "fahrenheit / no waits");
  CHECK(r.tempUnit == 'F' && r.temp == 194, "fahrenheit");

  // The coffee's name, in quotes
  CHECK(show("\"Ethiopia Guji\", V60, 90C, 45(10):[45]:205(35):{2:20}", r), "named recipe didn't parse");
  CHECK(!strcmp(r.name, "Ethiopia Guji") && !strcmp(r.brewer, "V60") && r.temp == 90 && r.count == 4, "named: '%s' '%s'", r.name,
        r.brewer);
  CHECK(show("\xE2\x80\x9C" "Finca 1931 Gesha" "\xE2\x80\x9D Kalita 92C 15g 50(10):200(40)", r), "curly quotes didn't parse");
  CHECK(!strcmp(r.name, "Finca 1931 Gesha") && !strcmp(r.brewer, "Kalita"), "curly quotes, digits: '%s' '%s'", r.name, r.brewer);
  CHECK(show("\"  Caf\xC3\xA9 Pe\xC3\xB1" "as  \", V60, 45(10)", r) && !strcmp(r.name, "Caf\xC3\xA9 Pe\xC3\xB1" "as"),
        "accents and padding: '%s'", r.name);
  CHECK(show("V60, 45(10):200(30), \"Guji\"", r) && !strcmp(r.name, "Guji") && !strcmp(r.brewer, "V60"), "name after the steps");
  CHECK(show("\"\", V60, 45(10)", r) && !r.name[0], "empty name");
  char err[80];
  CHECK(!parseRecipe("\"Ethiopia, V60, 45(10)", &r, err, sizeof err) && strstr(err, "Expected closing quote"), "unclosed quote: %s", err);
  CHECK(!parseRecipe("\"A\" \"B\" V60 45(10)", &r, err, sizeof err) && strstr(err, "Only one name in quotes at character 5"),
        "two names: %s", err);
  CHECK(!parseRecipe("\"0123456789012345678901234567890123456789\" 45(10)", &r, err, sizeof err) &&
            strstr(err, "Name too long at character 2"),
        "40-character name: %s", err);
  CHECK(parseRecipe("\"012345678901234567890123456789012345678\" 45(10)", &r, err, sizeof err) && strlen(r.name) == 39,
        "39 characters fit");

  // Mistakes should be reported, not guessed at
  CHECK(!show("V60, 90C, 45(10):[45:205(35)", r), "unclosed wait accepted");
  CHECK(!show("V60, 90C, 45:[45]", r), "pour without time accepted");
  CHECK(!show("V60, 90C, [45]:{2:20}", r), "recipe without pours accepted");
  CHECK(!show("V60, 90C, 45(10):{2:20}:100(20)", r), "drawdown in the middle accepted");

  printf("\n%s (%d failures)\n", fails ? "FAILED" : "all passed", fails);
  return fails ? 1 : 0;
}
