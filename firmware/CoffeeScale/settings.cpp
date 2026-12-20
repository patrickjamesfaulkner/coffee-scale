#include "settings.h"
#include <Preferences.h>
#include <math.h>

Settings settings;

static const char* NVS_NAMESPACE = "scale";
static const uint16_t SETTINGS_VERSION = 5;   // bump when the struct layout changes

//                                   field                   title          min  max step dec unit   prefix zero
const NumField NUM_FIELDS[F_COUNT] = {
  /* F_BRIGHTNESS */ { &Settings::brightness, "Brightness",    5, 100,  5, 0, "%",   "",   nullptr },
  /* F_SLEEP      */ { &Settings::sleepMin,   "Sleep after",   0,  30,  1, 0, "min", "",   "Never" },
  /* F_RATIO      */ { &Settings::ratioX10,   "Ratio",       100, 200,  1, 1, "",    "1:", nullptr },
  /* F_CALWEIGHT  */ { &Settings::calWeightG, "Cal weight",   20, 1000, 5, 0, "g",   "",   nullptr },
};

static const char* const AUTO_TIMER_NAMES[] = { "Off", "On pour", "After coffee" };
static const char* const OVERTIME_NAMES[] = { "2:20 +8", "2:28" };
static const char* const RESOLUTION_NAMES[] = { "1 g", "0.1 g", "0.01 g" };
const ChoiceField CHOICE_FIELDS[C_COUNT] = {
  /* C_AUTOTIMER  */ { &Settings::autoTimer, "Auto timer", 3, AUTO_TIMER_NAMES },
  /* C_OVERTIME   */ { &Settings::overtime,  "Overtime",   2, OVERTIME_NAMES },
  /* C_RESOLUTION */ { &Settings::decimals,  "Resolution", 3, RESOLUTION_NAMES },
};

static void setDefaults() {
  settings.accentHue  = 190;   // cyan
  settings.accentSat  = 85;
  settings.brightness = 80;
  settings.sleepMin   = 5;
  settings.autoTimer  = AUTO_ON_POUR;
  settings.ratioX10   = 167;   // 15 g : 250 g
  settings.calWeightG = 100;
  settings.decimals   = 1;
  settings.mode       = MODE_SCALE;
  settings.recipeIdx  = 0;
  settings.overtime   = OVERTIME_COUNT_UP;
}

static int clampInt(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

void settingsSanitize() {
  for (int i = 0; i < F_COUNT; i++) {
    const NumField& f = NUM_FIELDS[i];
    int& v = settings.*(f.field);
    v = clampInt(v, f.min, f.max);
  }
  for (int i = 0; i < C_COUNT; i++) {
    int& v = settings.*(CHOICE_FIELDS[i].field);
    v = clampInt(v, 0, CHOICE_FIELDS[i].count - 1);
  }
  settings.accentHue = clampInt(settings.accentHue, 0, 359);
  settings.accentSat = clampInt(settings.accentSat, 0, 100);
  settings.mode = clampInt(settings.mode, 0, MODE_COUNT - 1);
  settings.recipeIdx = clampInt(settings.recipeIdx, 0, 99);
}

void settingsLoad() {
  setDefaults();
  Preferences prefs;
  if (prefs.begin(NVS_NAMESPACE, true)) {
    if (prefs.getUShort("ver", 0) == SETTINGS_VERSION &&
        prefs.getBytesLength("s") == sizeof(Settings)) {
      prefs.getBytes("s", &settings, sizeof(Settings));
    }
    prefs.end();
  }
  settingsSanitize();
}

void settingsSave() {
  settingsSanitize();
  Preferences prefs;
  if (prefs.begin(NVS_NAMESPACE, false)) {
    prefs.putUShort("ver", SETTINGS_VERSION);
    prefs.putBytes("s", &settings, sizeof(Settings));
    prefs.end();
  }
}

void settingsReset() {
  setDefaults();
  settingsSave();
}

uint32_t hsvToRgb(int h, int s, int v) {
  h %= 360;
  if (h < 0) h += 360;
  const float val = v / 100.0f;
  const float c = val * s / 100.0f;
  const float x = c * (1.0f - fabsf(fmodf(h / 60.0f, 2.0f) - 1.0f));
  const float m = val - c;
  float r, g, b;
  switch (h / 60) {
    case 0:  r = c; g = x; b = 0; break;
    case 1:  r = x; g = c; b = 0; break;
    case 2:  r = 0; g = c; b = x; break;
    case 3:  r = 0; g = x; b = c; break;
    case 4:  r = x; g = 0; b = c; break;
    default: r = c; g = 0; b = x; break;
  }
  auto to8 = [](float f) { return (uint32_t)clampInt((int)lroundf(f * 255.0f), 0, 255); };
  return (to8(r + m) << 16) | (to8(g + m) << 8) | to8(b + m);
}

uint32_t accentRgb() { return hsvToRgb(settings.accentHue, settings.accentSat, 100); }
