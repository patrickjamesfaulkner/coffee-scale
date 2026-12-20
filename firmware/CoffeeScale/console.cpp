#include "console.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "guide.h"
#include "recipes.h"
#include "settings.h"

namespace {
void (*out)(const char*) = nullptr;

void say(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void say(const char* fmt, ...) {
  char buf[160];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  out(buf);
}

void mmss(char* b, size_t n, unsigned s) { snprintf(b, n, "%u:%02u", s / 60, s % 60); }

// "3" -> index 2; -1 if it isn't a number
int recipeNumber(const char* arg) {
  char* end;
  const long v = strtol(arg, &end, 10);
  while (*end == ' ') end++;
  return (end == arg || *end) ? -1 : (int)v - 1;
}

void list() {
  if (!recipesCount()) { say("No recipes saved. Add one with: add <brew code>"); return; }
  for (int i = 0; i < recipesCount(); i++) say("%2d  %s", i + 1, recipeCode(i));
}

void show(int i) {
  Recipe r;
  if (!recipeGet(i, &r)) { say("No recipe %d (there are %d)", i + 1, recipesCount()); return; }
  char title[40];
  recipeTitle(r, title, sizeof title);
  say("%s: %.0f g coffee, %.0f g water (1:%.1f)", title, recipeDose(r), recipeWater(r), recipeRatio(r));
  PlanStep p[RECIPE_MAX_STEPS];
  const int n = planRecipe(r, p, RECIPE_MAX_STEPS);
  for (int k = 0; k < n; k++) {
    char a[8], b[8];
    mmss(a, sizeof a, p[k].start);
    mmss(b, sizeof b, p[k].end);
    const char* note = p[k].note ? p[k].note : "";
    switch (p[k].kind) {
      case STEP_POUR:     say("  %s-%s  pour %.0f g, to %.0f g  %s", a, b, p[k].toG - p[k].fromG, p[k].toG, note); break;
      case STEP_WAIT:     say("  %s-%s  wait", a, b); break;
      case STEP_DRAWDOWN: say("  %s-%s  drawdown", a, b); break;
    }
  }
}
}  // namespace

void consoleLine(const char* line, void (*print)(const char*)) {
  out = print;
  while (*line == ' ' || *line == '\t') line++;
  char cmd[8] = { 0 };
  size_t n = 0;
  while (isalpha((unsigned char)line[n]) && n + 1 < sizeof cmd) { cmd[n] = (char)tolower((unsigned char)line[n]); n++; }
  const char* arg = line + n;
  while (*arg == ' ' || *arg == '\t') arg++;
  char err[96];

  if (!line[0]) return;
  if (!strcmp(cmd, "help")) {
    say("Commands:");
    say("  list            the saved recipes, numbered");
    say("  show <n>        recipe n step by step");
    say("  add <code>      save a brew code, e.g. add V60, 90C, 45(10):[45]:205(35):{2:20}");
    say("  set <n> <code>  replace recipe n");
    say("  del <n>         delete recipe n");
    say("  reset           back to the two example recipes");
    say("  info            the scale's name, firmware, accent colour and recipe count");
  } else if (!strcmp(cmd, "info")) {     // one "key value" per line (the web page reads the accent)
    say("name %s", BLE_NAME);
    say("firmware %s", FIRMWARE_VERSION);
    say("accent #%06lX", (unsigned long)accentRgb());
    say("recipes %d of %d", recipesCount(), MAX_RECIPES);
  } else if (!strcmp(cmd, "list")) {
    list();
  } else if (!strcmp(cmd, "show")) {
    show(recipeNumber(arg));
  } else if (!strcmp(cmd, "add")) {
    if (!*arg) say("Add what? e.g. add V60, 90C, 45(10):[45]:205(35):{2:20}");
    else if (!recipesAdd(arg, err, sizeof err)) say("Not added: %s", err);
    else {
      say("Added as recipe %d", recipesCount());
      show(recipesCount() - 1);
    }
  } else if (!strcmp(cmd, "set")) {
    char* end;
    const long n = strtol(arg, &end, 10);
    const char* code = end;
    while (*code == ' ') code++;
    if (end == arg) say("Set which? e.g. set 2 V60, 90C, 45(10):[45]:205(35):{2:20}");
    else if (!*code) say("Set recipe %ld to what? e.g. set %ld V60, 90C, 45(10):[45]:205(35):{2:20}", n, n);
    else if (!recipesSet((int)n - 1, code, err, sizeof err)) say("Not saved: %s", err);
    else {
      say("Saved recipe %ld", n);
      show((int)n - 1);
    }
  } else if (!strcmp(cmd, "del")) {
    const int i = recipeNumber(arg);
    if (!recipesDelete(i, err, sizeof err)) say("%s", err);
    else say("Deleted. %d left", recipesCount());
  } else if (!strcmp(cmd, "reset")) {
    recipesReset();
    say("Back to the example recipes");
    list();
  } else {
    say("Unknown command '%s'. Type help for the list", line);
  }
}
