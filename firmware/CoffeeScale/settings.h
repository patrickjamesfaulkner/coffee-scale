// Persistent settings (stored in flash via Preferences/NVS)
#pragma once
#include <stdint.h>

struct Settings {
  int accentHue;      // accent colour hue, 0-359
  int accentSat;      // accent colour saturation, 0-100 (0 = white)
  int brightness;     // screen brightness, percent
  int sleepMin;       // sleep after this many idle minutes, 0 = never
  int autoTimer;      // AutoTimer: when the timer starts by itself
  int ratioX10;       // brew ratio 1:N, stored as N x 10 (167 = 1:16.7)
  int calWeightG;     // the known weight used to calibrate
  int decimals;       // weight readout: 0 = whole grams, 1 = 0.1 g, 2 = 0.01 g
  int mode;           // HomeMode: what the home screen does
  int recipeIdx;      // the recipe chosen for recipe mode
  int overtime;       // Overtime: how the timer shows time past a recipe's end
};

enum Overtime { OVERTIME_COUNT_UP, OVERTIME_TOTAL };   // 2:20 +8, or 2:28

enum HomeMode { MODE_SCALE, MODE_RATIO, MODE_RECIPE, MODE_COUNT };

enum AutoTimer { AUTO_OFF, AUTO_ON_POUR, AUTO_AFTER_COFFEE };

// Numeric settings that the UI edits with the generic number editor.
enum FieldId { F_BRIGHTNESS, F_SLEEP, F_RATIO, F_CALWEIGHT, F_COUNT };

struct NumField {
  int Settings::*field;
  const char* title;
  int min, max, step;
  uint8_t decimals;   // 1 = value is stored in tenths
  const char* unit;
  const char* prefix; // shown before the value, e.g. "1:" for ratios
  const char* zero;   // shown instead of 0, e.g. "Never" (nullptr = show 0)
};

// Settings with a few named options. The UI steps to the next one on each tap.
enum ChoiceId { C_AUTOTIMER, C_OVERTIME, C_RESOLUTION, C_COUNT };

struct ChoiceField {
  int Settings::*field;
  const char* title;
  int count;
  const char* const* names;
};

extern Settings settings;
extern const NumField NUM_FIELDS[F_COUNT];
extern const ChoiceField CHOICE_FIELDS[C_COUNT];

void settingsLoad();
void settingsSave();
void settingsReset();
void settingsSanitize();
uint32_t accentRgb();
uint32_t hsvToRgb(int h, int s, int v);   // h 0-359, s/v 0-100 -> 0xRRGGBB
