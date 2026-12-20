// Prints how the scale's parser reads each brew code on stdin, one per line, for
// comparison with the web page's port (brewcode_check.js). See `make web`.
#include <cstdio>
#include <iostream>
#include <string>
#include "recipe.h"

static const char* kind(StepKind k) { return k == STEP_POUR ? "pour" : k == STEP_WAIT ? "wait" : "drawdown"; }

int main() {
  std::string line;
  while (std::getline(std::cin, line)) {
    Recipe r;
    char err[96];
    if (!parseRecipe(line.c_str(), &r, err, sizeof err)) {
      printf("ERR|%s\n", err);
      continue;
    }
    printf("OK|%s|%s|%.3f%c|%.3f|%s", r.name, r.brewer, r.temp, r.tempUnit, r.doseG, r.notes);
    for (int i = 0; i < r.count; i++)
      printf("|%s %.3f %u %s", kind(r.steps[i].kind), r.steps[i].grams, r.steps[i].seconds, r.steps[i].note);
    printf("|water %.3f ratio %.3f", recipeWater(r), recipeRatio(r));
    for (float dose : { 0.0f, 16.5f }) {
      PlanStep p[RECIPE_MAX_STEPS];
      const int n = planRecipe(r, p, RECIPE_MAX_STEPS, dose);
      for (int i = 0; i < n; i++)
        printf("|%u-%u %.3f-%.3f %s", p[i].start, p[i].end, p[i].fromG, p[i].toG, p[i].note ? p[i].note : "");
    }
    printf("\n");
  }
  return 0;
}
