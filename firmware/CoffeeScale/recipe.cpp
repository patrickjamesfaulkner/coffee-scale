#include "recipe.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

bool isClose(char c) { return c == ')' || c == ']' || c == '}'; }

// A quote at p: " or a curly one (U+201C, U+201D). Returns its length in bytes, 0 if none.
int quoteAt(const char* p) {
  if (*p == '"') return 1;
  if ((unsigned char)p[0] == 0xE2 && (unsigned char)p[1] == 0x80 && ((unsigned char)p[2] == 0x9C || (unsigned char)p[2] == 0x9D)) return 3;
  return 0;
}
bool isWordChar(char c) { return isalnum((unsigned char)c) || c == '-' || c == '\'' || c == '.' || c == '/' || c == '&'; }
void skipSpace(const char*& p) { while (*p == ' ' || *p == '\t') p++; }

// "45" or "2:20" -> seconds
bool readTime(const char*& p, uint16_t* out) {
  skipSpace(p);
  if (!isdigit((unsigned char)*p)) return false;
  char* end;
  long a = strtol(p, &end, 10);
  p = end;
  if (*p == ':' && isdigit((unsigned char)p[1])) {
    long b = strtol(p + 1, &end, 10);
    if (b >= 60) return false;
    p = end;
    a = a * 60 + b;
  }
  if (a < 0 || a > 3600) return false;
  *out = (uint16_t)a;
  return true;
}

// A group of words, e.g. "Kalita Wave" or "swirl pour". Stops before a word
// that starts with a digit, so "V60 90C" reads as the name "V60" then a temperature.
void readWords(const char*& p, char* dst, size_t n) {
  size_t len = strlen(dst);
  if (len && len + 1 < n) dst[len++] = ' ';
  for (;;) {
    while (isWordChar(*p)) {
      if (len + 1 < n) dst[len++] = *p;
      p++;
    }
    const char* q = p;
    skipSpace(q);
    if (q != p && isalpha((unsigned char)*q)) {
      if (len + 1 < n) dst[len++] = ' ';
      p = q;
      continue;
    }
    break;
  }
  dst[len] = 0;
}

}  // namespace

bool parseRecipe(const char* code, Recipe* r, char* err, size_t errLen) {
  memset(r, 0, sizeof *r);
  r->tempUnit = 'C';
  const char* p = code;
  bool seenStep = false;
  auto fail = [&](const char* msg) {
    snprintf(err, errLen, "%s at character %d", msg, (int)(p - code) + 1);
    return false;
  };
  auto addStep = [&](StepKind k) -> BrewStep* {
    if (r->count >= RECIPE_MAX_STEPS) return nullptr;
    BrewStep* s = &r->steps[r->count++];
    s->kind = k;
    seenStep = true;
    return s;
  };

  while (*p) {
    const char ch = *p;
    if (ch == ' ' || ch == '\t' || ch == ',' || ch == ':' || ch == ';' || ch == '\n' || ch == '\r') { p++; continue; }

    if (isdigit((unsigned char)ch)) {
      char* end;
      const double v = strtod(p, &end);
      p = end;
      const char* q = p;
      skipSpace(q);
      if (*q == '(') {                                   // pour: 45(10) or 45(10 swirl)
        p = q + 1;
        BrewStep* s = addStep(STEP_POUR);
        if (!s) return fail("Too many steps");
        s->grams = (float)v;
        if (!readTime(p, &s->seconds)) return fail("Expected pour time in seconds");
        skipSpace(p);
        if (isalpha((unsigned char)*p)) readWords(p, s->note, sizeof s->note);
        skipSpace(p);
        if (!isClose(*p)) return fail("Expected ')'");
        p++;
        continue;
      }
      if ((unsigned char)p[0] == 0xC2 && (unsigned char)p[1] == 0xB0) p += 2;   // degree sign
      const char u = (char)toupper((unsigned char)*p);
      if ((u == 'C' || u == 'F') && !isalpha((unsigned char)p[1])) {          // 90C
        r->temp = (float)v;
        r->tempUnit = u;
        p++;
        continue;
      }
      if (u == 'G' && !isalpha((unsigned char)p[1])) {                         // 15g
        r->doseG = (float)v;
        p++;
        continue;
      }
      return fail("Number needs a unit (C, g) or a pour time like 45(10)");
    }

    if (const int q = quoteAt(p)) {                      // the coffee's name: "Ethiopia Guji"
      if (r->name[0]) return fail("Only one name in quotes");
      p += q;
      const char* start = p;
      while (*p && !quoteAt(p)) p++;
      if (!*p) return fail("Expected closing quote");
      while (start < p && *start == ' ') start++;
      const char* end = p;
      while (end > start && end[-1] == ' ') end--;
      if (end - start > RECIPE_NAME_MAX) {
        p = start;
        return fail("Name too long");
      }
      memcpy(r->name, start, end - start);
      r->name[end - start] = 0;
      p += quoteAt(p);
      continue;
    }

    if (ch == '[' || ch == '{') {                        // wait [45], drawdown {2:20}
      p++;
      BrewStep* s = addStep(ch == '[' ? STEP_WAIT : STEP_DRAWDOWN);
      if (!s) return fail("Too many steps");
      if (!readTime(p, &s->seconds)) return fail(ch == '[' ? "Expected wait time" : "Expected drawdown time");
      skipSpace(p);
      if (!isClose(*p)) return fail("Expected closing bracket");
      p++;
      continue;
    }

    if (isalpha((unsigned char)ch)) {                    // brewer name, or notes after the steps
      if (!seenStep && !r->brewer[0]) readWords(p, r->brewer, sizeof r->brewer);
      else readWords(p, r->notes, sizeof r->notes);
      continue;
    }
    return fail("Unexpected character");
  }

  bool anyPour = false;
  for (int i = 0; i < r->count; i++) {
    if (r->steps[i].kind == STEP_POUR) anyPour = true;
    if (r->steps[i].kind == STEP_DRAWDOWN && i != r->count - 1) {
      snprintf(err, errLen, "Drawdown {..} must be the last step");
      return false;
    }
  }
  if (!anyPour) {
    snprintf(err, errLen, "No pours found, e.g. 45(10)");
    return false;
  }
  return true;
}

int planRecipe(const Recipe& r, PlanStep* out, int maxSteps, float doseG) {
  const float scale = doseG > 0 ? doseG / recipeDose(r) : 1.0f;
  int n = 0;
  uint16_t t = 0;
  float w = 0;
  for (int i = 0; i < r.count && n < maxSteps; i++) {
    const BrewStep& s = r.steps[i];
    PlanStep ps;
    ps.kind = s.kind;
    ps.start = t;
    ps.fromG = w;
    ps.note = s.note[0] ? s.note : (s.kind == STEP_POUR && r.notes[0] ? r.notes : nullptr);
    switch (s.kind) {
      case STEP_POUR:     w += s.grams * scale; t += s.seconds; break;
      case STEP_WAIT:     t += s.seconds; break;
      case STEP_DRAWDOWN: if (s.seconds > t) t = s.seconds; break;   // finish by this total time
    }
    ps.end = t;
    ps.toG = w;
    out[n++] = ps;
  }
  return n;
}

float recipeDose(const Recipe& r) { return r.doseG > 0 ? r.doseG : DEFAULT_DOSE_G; }

float recipeRatio(const Recipe& r) { return recipeWater(r) / recipeDose(r); }

float recipeWater(const Recipe& r) {
  float w = 0;
  for (int i = 0; i < r.count; i++)
    if (r.steps[i].kind == STEP_POUR) w += r.steps[i].grams;
  return w;
}
