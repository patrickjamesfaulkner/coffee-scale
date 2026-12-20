#include "guide.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "brew.h"
#include "settings.h"

#define BULLET "\xE2\x80\xA2"   // U+2022, in the built-in fonts
#define DEGREE "\xC2\xB0"       // U+00B0

namespace {
constexpr float ON_TARGET_G = 0.5f;   // within this of a target counts as on it
constexpr float SHORT_G = 2.0f;       // during a wait, a pour this far short asks to be finished

int frac1000(float num, float den) {
  if (den <= 0) return 1000;
  const float f = num / den;
  return f <= 0 ? 0 : f >= 1 ? 1000 : (int)lroundf(f * 1000);
}

// Seconds left, rounded up: "0:32"
void countdown(char* b, size_t n, const char* label, float seconds) {
  const unsigned s = (unsigned)ceilf(fmaxf(seconds, 0));
  snprintf(b, n, "%s %u:%02u", label, s / 60, s % 60);
}

// "TO 254 g", then "ON TARGET", then "+1.2 g OVER"
bool targetText(char* b, size_t n, float water, float target) {
  const float over = water - target;
  if (over > ON_TARGET_G) snprintf(b, n, "+%.1f g OVER", over);
  else if (over >= -ON_TARGET_G) snprintf(b, n, "ON TARGET");
  else snprintf(b, n, "TO %ld g", lroundf(target));
  return over < -ON_TARGET_G;
}

void upperCopy(char* dst, size_t n, const char* src) {
  size_t i = 0;
  for (; src[i] && i + 1 < n; i++) dst[i] = (char)toupper((unsigned char)src[i]);
  dst[i] = 0;
}

void ratioText(char* b, size_t n, float water, float dose) {
  snprintf(b, n, "1:%.1f", dose > 0 ? water / dose : 0.0f);
}

void ratioMode(const GuideIn& in, GuideOut* o) {
  snprintf(o->pill, sizeof o->pill, "RATIO 1:%.1f", in.ratio);
  if (in.phase == brew::WAIT_COFFEE && in.timer == TIMER_IDLE) {
    snprintf(o->caption, sizeof o->caption, "ADD COFFEE");
    o->captionAccent = true;
    o->bigG = in.grams;
    return;
  }
  o->bigG = in.waterG;
  if (in.doseG <= 0) {                     // brewing without a weighed dose: nothing to aim at
    snprintf(o->caption, sizeof o->caption, "NO DOSE WEIGHED");
    return;
  }
  snprintf(o->top, sizeof o->top, "%.1f g", in.doseG);
  const float target = in.doseG * in.ratio;
  o->ring = frac1000(in.waterG, target);
  if (in.timer == TIMER_STOPPED) {
    ratioText(o->caption, sizeof o->caption, in.waterG, in.doseG);
    return;
  }
  o->captionAccent = targetText(o->caption, sizeof o->caption, in.waterG, target);
}

void recipeMode(const GuideIn& in, GuideOut* o) {
  const Recipe& r = *in.recipe;
  const float dose = in.doseG > 0 ? in.doseG : recipeDose(r);   // not weighed: as written
  PlanStep plan[RECIPE_MAX_STEPS];
  const int n = planRecipe(r, plan, RECIPE_MAX_STEPS, in.doseG > 0 ? in.doseG : 0);
  int pours = 0, firstPour = -1;
  for (int i = 0; i < n; i++)
    if (plan[i].kind == STEP_POUR) {
      if (firstPour < 0) firstPour = i;
      pours++;
    }

  if (in.timer == TIMER_IDLE) {
    char title[64];
    recipeShortTitle(r, title, sizeof title);
    screenText(title, o->pill, sizeof o->pill);
    if (in.phase == brew::WAIT_COFFEE) {
      snprintf(o->caption, sizeof o->caption, "ADD COFFEE");
      o->captionAccent = true;
      o->bigG = in.grams;
      return;
    }
    snprintf(o->top, sizeof o->top, "%.1f g", in.doseG);
    o->bigG = in.waterG;
    const PlanStep& p = plan[firstPour];
    snprintf(o->caption, sizeof o->caption, "POUR TO %ld g", lroundf(p.toG));
    o->captionAccent = true;
    o->ring = frac1000(in.waterG, p.toG);
    return;
  }

  // Brewing: the step is set by the clock
  o->bigG = in.waterG;
  if (in.doseG > 0) snprintf(o->top, sizeof o->top, "%.1f g", in.doseG);
  else snprintf(o->top, sizeof o->top, "%g g", dose);
  const float t = in.elapsedMs / 1000.0f;
  o->endS = plan[n - 1].end;
  o->over = t >= o->endS;
  int i = 0;
  while (i < n && t >= plan[i].end) i++;
  if (i == n || in.timer == TIMER_STOPPED) {
    snprintf(o->pill, sizeof o->pill, in.timer == TIMER_STOPPED ? "DONE" : "OVER");
    ratioText(o->caption, sizeof o->caption, in.waterG, dose);
    o->ring = 1000;
    return;
  }

  const PlanStep& s = plan[i];
  const float stepFrac = (t - s.start) / fmaxf(s.end - s.start, 1);
  switch (s.kind) {
    case STEP_POUR: {
      int k = 0;
      for (int j = 0; j <= i; j++) k += plan[j].kind == STEP_POUR;
      const bool bloom = i == firstPour && pours > 1 && i + 1 < n && plan[i + 1].kind == STEP_WAIT;
      if (bloom) snprintf(o->pill, sizeof o->pill, "BLOOM");
      else snprintf(o->pill, sizeof o->pill, "POUR %d OF %d", k, pours);
      if (s.note) {
        upperCopy(o->top, sizeof o->top, s.note);
        o->topAccent = true;
      }
      o->captionAccent = targetText(o->caption, sizeof o->caption, in.waterG, s.toG);
      o->ring = frac1000(in.waterG - s.fromG, s.toG - s.fromG);
      o->pace = frac1000(stepFrac, 1);
      return;
    }
    case STEP_WAIT:
      snprintf(o->pill, sizeof o->pill, "WAIT");
      if (in.waterG < s.fromG - SHORT_G) {       // the last pour isn't finished: that comes first
        snprintf(o->caption, sizeof o->caption, "TO %ld g", lroundf(s.fromG));
        o->captionAccent = true;
      } else {
        countdown(o->caption, sizeof o->caption, i + 1 < n && plan[i + 1].kind == STEP_POUR ? "NEXT" : "WAIT",
                  s.end - t);
      }
      break;
    case STEP_DRAWDOWN:
      snprintf(o->pill, sizeof o->pill, "DRAWDOWN");
      countdown(o->caption, sizeof o->caption, "ENDS", s.end - t);
      break;
  }
  o->ring = frac1000(stepFrac, 1);
  o->ringTime = true;
}

void scaleMode(const GuideIn& in, GuideOut* o) {
  snprintf(o->pill, sizeof o->pill, "SCALE");
  o->bigG = in.grams;
  if (in.autoTimer != AUTO_AFTER_COFFEE) return;
  if (in.doseG > 0) snprintf(o->pill, sizeof o->pill, "DOSE %.1f g", in.doseG);
  else if (in.phase == brew::WAIT_COFFEE && in.timer == TIMER_IDLE) snprintf(o->pill, sizeof o->pill, "ADD COFFEE");
}
}  // namespace

// Joins the non-empty parts with " • "
static void joinParts(char* buf, size_t n, const char* const* parts, int count) {
  size_t len = 0;
  buf[0] = 0;
  for (int i = 0; i < count; i++) {
    if (!parts[i][0] || len >= n) continue;
    len += snprintf(buf + len, n - len, "%s%s", len ? " " BULLET " " : "", parts[i]);
  }
}

void recipeTitle(const Recipe& r, char* buf, size_t n) {
  char temp[16] = "";
  if (r.temp > 0) snprintf(temp, sizeof temp, "%.0f" DEGREE "%c", r.temp, r.tempUnit);
  const char* first = r.name[0] ? r.name : r.brewer[0] ? r.brewer : "Recipe";
  const char* parts[] = { first, r.name[0] ? r.brewer : "", temp };
  joinParts(buf, n, parts, 3);
}

void recipeShortTitle(const Recipe& r, char* buf, size_t n) {
  if (r.name[0]) snprintf(buf, n, "%s", r.name);
  else recipeTitle(r, buf, n);
}

void recipeSubtitle(const Recipe& r, char* buf, size_t n) {
  char temp[16] = "";
  if (r.temp > 0) snprintf(temp, sizeof temp, "%.0f" DEGREE "%c", r.temp, r.tempUnit);
  const char* parts[] = { r.brewer, temp };
  if (r.name[0]) joinParts(buf, n, parts, 2);
  else if (n) buf[0] = 0;
}

void screenText(const char* in, char* out, size_t n) {
  // U+00C0 to U+00FF without their accents
  static const char LATIN1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
  static_assert(sizeof LATIN1 == 65, "one letter for each of U+00C0..U+00FF");
  size_t len = 0;
  const unsigned char* p = (const unsigned char*)in;
  while (*p && n && len + 1 < n) {
    if (p[0] < 0x80) { out[len++] = (char)*p++; continue; }
    // Decode one UTF-8 character (malformed bytes count as one unknown character each)
    int extra = p[0] >= 0xF0 ? 3 : p[0] >= 0xE0 ? 2 : p[0] >= 0xC0 ? 1 : 0;
    uint32_t c = extra == 3 ? p[0] & 0x07 : extra == 2 ? p[0] & 0x0F : p[0] & 0x1F;
    int i = 1;
    for (; i <= extra && (p[i] & 0xC0) == 0x80; i++) c = (c << 6) | (p[i] & 0x3F);
    if (extra == 0 || i <= extra) { out[len++] = '?'; p += i; continue; }
    p += i;
    if (c == 0xB0 || c == 0x2022) {                 // ° and • are in the fonts
      const char* keep = c == 0xB0 ? DEGREE : BULLET;
      const size_t k = strlen(keep);
      if (len + k + 1 > n) break;
      memcpy(out + len, keep, k);
      len += k;
    } else if (c >= 0xC0 && c <= 0xFF) {
      out[len++] = LATIN1[c - 0xC0];
    } else {
      out[len++] = '?';
    }
  }
  if (n) out[len] = 0;
}

void guide(const GuideIn& in, GuideOut* o) {
  memset(o, 0, sizeof *o);
  o->ring = -1;
  o->pace = -1;
  o->endS = -1;
  if (in.mode == MODE_RATIO) ratioMode(in, o);
  else if (in.mode == MODE_RECIPE && in.recipe) recipeMode(in, o);
  else scaleMode(in, o);
  if (in.mode == MODE_RECIPE && !in.recipe) snprintf(o->pill, sizeof o->pill, "NO RECIPES");
}
