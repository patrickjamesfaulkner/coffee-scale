#include "recipes.h"
#include <Preferences.h>
#include <stdio.h>
#include <string.h>

static const char* NVS_NAMESPACE = "recipes";
static const uint16_t RECIPES_VERSION = 2;   // bump when the stored layout changes (1 had 120-byte codes)
static const int V1_CODE_MAX = 120;

static const char* const EXAMPLES[] = {
  "V60, 90C, 45(10):[45]:205(35):{2:20}",
  "Orea, 90C, 45(10):[45]:205(35):{2:00}, swirl pour",
};

static char codes[MAX_RECIPES][RECIPE_CODE_MAX];
static int count = 0;
static uint32_t version = 1;

static void save() {
  Preferences prefs;
  if (prefs.begin(NVS_NAMESPACE, false)) {
    prefs.putUShort("ver", RECIPES_VERSION);
    prefs.putUShort("n", (uint16_t)count);
    prefs.putBytes("codes", codes, sizeof codes);
    prefs.end();
  }
  version++;
}

static void loadExamples() {
  memset(codes, 0, sizeof codes);
  count = 0;
  for (const char* e : EXAMPLES) snprintf(codes[count++], RECIPE_CODE_MAX, "%s", e);
}

void recipesLoad() {
  loadExamples();
  Preferences prefs;
  if (prefs.begin(NVS_NAMESPACE, true)) {
    const int n = prefs.getUShort("n", 0xFFFF);
    const uint16_t ver = prefs.getUShort("ver", 0);
    if (ver == RECIPES_VERSION && n <= MAX_RECIPES && prefs.getBytesLength("codes") == sizeof codes) {
      prefs.getBytes("codes", codes, sizeof codes);
      count = n;
    } else if (ver == 1 && n <= MAX_RECIPES && prefs.getBytesLength("codes") == MAX_RECIPES * V1_CODE_MAX) {
      // Saved by the first firmware, with shorter codes: carried across
      char old[MAX_RECIPES][V1_CODE_MAX];
      prefs.getBytes("codes", old, sizeof old);
      memset(codes, 0, sizeof codes);
      for (int i = 0; i < n; i++) memcpy(codes[i], old[i], V1_CODE_MAX - 1);
      count = n;
    }
    for (int i = 0; i < MAX_RECIPES; i++) codes[i][RECIPE_CODE_MAX - 1] = 0;
    prefs.end();
  }
  version++;
}

int recipesCount() { return count; }
const char* recipeCode(int i) { return i >= 0 && i < count ? codes[i] : ""; }
uint32_t recipesVersion() { return version; }

bool recipeGet(int i, Recipe* out) {
  if (i < 0 || i >= count) return false;
  char err[64];
  return parseRecipe(codes[i], out, err, sizeof err);
}

// A code that fits and parses (err says why not)
static bool checkCode(const char*& code, char* err, size_t errLen) {
  while (*code == ' ') code++;
  if (strlen(code) >= RECIPE_CODE_MAX) {
    snprintf(err, errLen, "Too long: brew codes can be up to %d characters", RECIPE_CODE_MAX - 1);
    return false;
  }
  Recipe r;
  return parseRecipe(code, &r, err, errLen);
}

bool recipesAdd(const char* code, char* err, size_t errLen) {
  if (count >= MAX_RECIPES) {
    snprintf(err, errLen, "Full: delete one first (up to %d recipes)", MAX_RECIPES);
    return false;
  }
  if (!checkCode(code, err, errLen)) return false;
  snprintf(codes[count++], RECIPE_CODE_MAX, "%s", code);
  save();
  return true;
}

bool recipesSet(int i, const char* code, char* err, size_t errLen) {
  if (i < 0 || i >= count) {
    snprintf(err, errLen, "No recipe %d (there are %d)", i + 1, count);
    return false;
  }
  if (!checkCode(code, err, errLen)) return false;
  snprintf(codes[i], RECIPE_CODE_MAX, "%s", code);
  save();
  return true;
}

bool recipesDelete(int i, char* err, size_t errLen) {
  if (i < 0 || i >= count) {
    snprintf(err, errLen, "No recipe %d (there are %d)", i + 1, count);
    return false;
  }
  memmove(codes[i], codes[i + 1], (size_t)(count - i - 1) * RECIPE_CODE_MAX);
  count--;
  memset(codes[count], 0, RECIPE_CODE_MAX);
  save();
  return true;
}

void recipesReset() {
  loadExamples();
  save();
}
