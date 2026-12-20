// Brew recipe code parser
//
//   V60, 90C, 45(10):[45]:205(35):{2:20}
//   Orea, 90C 45(10):[45]:205(35):{2:00], swirl pour
//   "Ethiopia Guji", V60, 90C, 45(10):[45]:205(35):{2:20}
//
//   "..."       the coffee's name, in quotes (anything but quotes; “smart” ones too)
//   name        brewer, before the steps                 V60, Orea, Kalita Wave
//   90C / 194F  water temperature                       (also 90°C)
//   15g         coffee dose the recipe is written for (optional, default 15 g)
//   45(10)      pour 45 g of water over 10 s             45(10 swirl) attaches a note to that pour
//   [45]        wait 45 s                                [1:05] also works
//   {2:20}      drawdown: brew finishes at 2:20 total
//   words after the steps are notes for the whole brew   swirl pour, static
//
// Steps are separated by ':'. Commas and spaces separate everything else, and
// a mismatched closing bracket like {2:00] is accepted.
// This file has no Arduino dependencies so it builds on the desktop for tests.
#pragma once
#include <stddef.h>
#include <stdint.h>

enum StepKind : uint8_t { STEP_POUR, STEP_WAIT, STEP_DRAWDOWN };

struct BrewStep {
  StepKind kind;
  float grams;        // pour: water added by this pour
  uint16_t seconds;   // pour: duration; wait: length; drawdown: total brew time to finish by
  char note[24];      // e.g. "swirl" for this pour only
};

static constexpr int RECIPE_MAX_STEPS = 16;
static constexpr float DEFAULT_DOSE_G = 15.0f;   // recipes are written for 15 g unless they say otherwise

static constexpr int RECIPE_NAME_MAX = 39;      // bytes of UTF-8

struct Recipe {
  char name[RECIPE_NAME_MAX + 1];   // the coffee, e.g. "Ethiopia Guji" ("" if not given)
  char brewer[20];
  float temp;         // 0 if not given
  char tempUnit;      // 'C' or 'F'
  float doseG;        // 0 if not given
  BrewStep steps[RECIPE_MAX_STEPS];
  uint8_t count;
  char notes[48];     // notes after the steps, e.g. "swirl pour"
};

// One step on the brew timeline
struct PlanStep {
  StepKind kind;
  uint16_t start, end;   // seconds from the start of the brew
  float fromG, toG;      // total water on the scale at the start and end of the step
  const char* note;      // the step's own note, else the recipe notes for pours
};

// Returns false and fills err (e.g. "Expected pour time at character 12") on a bad code
bool parseRecipe(const char* code, Recipe* out, char* err, size_t errLen);

// Lays the steps out on a timeline. Returns the number of PlanSteps written.
// doseG = the coffee actually on the scale: pours are scaled by doseG / recipeDose()
// so the ratio stays the same. Times stay as written. 0 = use the recipe as written.
int planRecipe(const Recipe& r, PlanStep* out, int maxSteps, float doseG = 0);

float recipeDose(const Recipe& r);    // dose the recipe is written for
float recipeWater(const Recipe& r);   // total water in grams, as written
float recipeRatio(const Recipe& r);   // water / dose, e.g. 16.7
