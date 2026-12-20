#include "ui.h"
#include <Arduino.h>
#include <lvgl.h>
#include "brew.h"
#include "cells.h"
#include "config.h"
#include "display.h"
#include "guide.h"
#include "phonelink.h"
#include "power.h"
#include "recipes.h"
#include "scale.h"
#include "settings.h"

// The shared lv_conf.h must be the current one from extras/ (big fonts, PSRAM heap)
#if !defined(PROJECT_LV_CONF_REV) || PROJECT_LV_CONF_REV < 3 || !LV_USE_TINY_TTF
#error "Outdated lv_conf.h: copy CoffeeScale/extras/lv_conf.h into your Arduino libraries folder again"
#endif

extern "C" const uint8_t font_montserrat_ttf[];
extern "C" const size_t font_montserrat_ttf_len;

// ---------------------------------------------------------------------------
// Layout is written in 240 px "design units" (the grinder's screen) and scaled
// to the real screen, so the same UI works on any round display.
// ---------------------------------------------------------------------------
static constexpr int32_t S(int32_t v) { return v * LCD_W / 240; }
static constexpr int32_t CX = LCD_W / 2;
static constexpr int32_t CY = LCD_H / 2;

// Palette: black and white, plus one user-selectable accent colour
static constexpr uint32_t C_BG      = 0x000000;
static constexpr uint32_t C_TEXT    = 0xFFFFFF;
static constexpr uint32_t C_DIM     = 0x8C8C8C;
static constexpr uint32_t C_TRACK   = 0x262626;
static constexpr uint32_t C_LINE    = 0x3A3A3A;
static constexpr uint32_t C_ROW     = 0x141414;
static constexpr uint32_t C_PRESSED = 0x2A2A2A;

// Fonts: built-in Montserrat up to 48 px, larger sizes rendered from the TTF
static const lv_font_t* FONT_S = &lv_font_montserrat_28;   // captions
static const lv_font_t* FONT_M = &lv_font_montserrat_32;   // rows, body
static const lv_font_t* FONT_L = &lv_font_montserrat_40;   // icons
static const lv_font_t* FONT_XL = &lv_font_montserrat_48;  // timer
// Weight readout: the largest size that fits inside the ring (long numbers like
// 1234.56 step down)
static constexpr int WEIGHT_SIZES[] = { 60, 52, 45, 39 };
static constexpr int WEIGHT_FONTS = sizeof(WEIGHT_SIZES) / sizeof(WEIGHT_SIZES[0]);
static constexpr int32_t WEIGHT_MAX_W = 160;               // design units
static lv_font_t* fontWeight[WEIGHT_FONTS];
static lv_font_t* fontValue = nullptr;                     // number editor value

static lv_style_t stScreen, stBtn, stBtnPressed, stBtnAccent, stAccentPressed, stBtnOn,
    stAccentText, stAccentArc, stDim, stRow, stRowPressed, stPill;

static lv_obj_t* curScr = nullptr;
static lv_obj_t *scrHome, *arcHome, *dotPace, *lblTop, *pillMode, *lblMode, *lblWeight, *lblUnit, *lblTime,
    *lblOver, *lblFlow, *btnTare, *btnTimer, *lblTimerBtn, *btnGear;
static lv_obj_t *scrModes, *modesList;
static lv_obj_t *scrPhone, *lblPhoneIcon, *lblPhoneStatus, *lblPhoneInfo;
static lv_obj_t *scrSettings, *settingsList;
static int curPage = -1;   // settings page on screen, -1 = the group list
static lv_obj_t *scrEdit, *edArc, *edTitle, *edValue, *edUnit;
static int edField = 0, edVal = 0, edRepeat = 0;
static lv_obj_t* edReturn = nullptr;
static lv_obj_t *scrAccent, *scrConfirm, *scrCal;

// Brew timer
enum TimerState { T_IDLE, T_RUNNING, T_STOPPED };
static TimerState tState = T_IDLE;
static uint32_t tStart = 0, tElapsed = 0;

// The start button is bigger while it's waiting to be pressed (except in recipe mode),
// so it's easy to hit; TARE and settings move out a little to make room
static constexpr int PLAY_SMALL = 50, PLAY_BIG = 62, SIDE_X = 50, SIDE_X_BIG = 58;   // design units

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
static lv_color_t col(uint32_t rgb) { return lv_color_hex(rgb); }

static void setText(lv_obj_t* label, const char* text) {
  if (strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

static void upperCopy(char* dst, size_t n, const char* src) {
  size_t i = 0;
  for (; src[i] && i + 1 < n; i++) dst[i] = toupper((unsigned char)src[i]);
  dst[i] = 0;
}

static void fmtField(char* buf, size_t n, int id, int v, bool withUnit) {
  const NumField& f = NUM_FIELDS[id];
  if (v == 0 && f.zero) {
    snprintf(buf, n, "%s", f.zero);
    return;
  }
  const char* unit = withUnit ? f.unit : "";
  const char* sep = (unit[0] && strcmp(unit, "%") != 0) ? " " : "";
  if (f.decimals) snprintf(buf, n, "%s%d.%d%s%s", f.prefix, v / 10, v % 10, sep, unit);
  else snprintf(buf, n, "%s%d%s%s", f.prefix, v, sep, unit);
}

static const char* unitLong(int id) {
  switch (id) {
    case F_BRIGHTNESS: return "PERCENT";
    case F_SLEEP:      return "MINUTES IDLE";
    case F_RATIO:      return "COFFEE : WATER";
    case F_CALWEIGHT:  return "GRAMS";
    default:           return "";
  }
}

// Input guard: a touch that STARTS just after a screen change (the second tap
// of a double-tap) or while a list is still gliding (a tap to stop it) is
// ignored until the finger lifts, so it can't hit whatever is now under it.
static constexpr uint32_t GUARD_SCREEN_MS = 300;
static constexpr uint32_t GUARD_SCROLL_MS = 120;
static uint32_t guardUntil = 0;

static void guardInput(uint32_t ms) {
  const uint32_t t = millis() + ms;
  if ((int32_t)(t - guardUntil) > 0) guardUntil = t;
}

static void onIndevPressed(lv_event_t* e) {
  if ((int32_t)(guardUntil - millis()) <= 0) return;
  lv_indev_t* indev = static_cast<lv_indev_t*>(lv_event_get_target(e));
  lv_indev_wait_release(indev);
  lv_indev_stop_processing(indev);   // the widget never sees this press
}

// Drop the touch in progress: the rest of it is ignored until the finger lifts
static void abandonTouch() {
  for (lv_indev_t* i = lv_indev_get_next(nullptr); i; i = lv_indev_get_next(i)) {
    lv_indev_reset(i, nullptr);
    lv_indev_wait_release(i);
  }
}

static void showScreen(lv_obj_t* scr) {
  if (scr == curScr) return;
  curScr = scr;
  guardInput(GUARD_SCREEN_MS);
  lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_FADE_IN, 120, 0, false);
}

static lv_obj_t* makeScreen() {
  lv_obj_t* s = lv_obj_create(nullptr);
  lv_obj_add_style(s, &stScreen, 0);
  lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
  // A touch that starts on blank screen stays there, so a stray swipe can't
  // slide onto a control
  lv_obj_add_flag(s, LV_OBJ_FLAG_PRESS_LOCK);
  return s;
}

static lv_obj_t* makeLabel(lv_obj_t* parent, const lv_font_t* font, const char* text, int x, int y) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_label_set_text(l, text);
  lv_obj_align(l, LV_ALIGN_CENTER, S(x), S(y));
  return l;
}

// Tap targets: sliding the finger off before lifting cancels the tap.
// (LVGL's default press lock would still "click" wherever the finger is lifted.)
static void tapTarget(lv_obj_t* o) { lv_obj_remove_flag(o, LV_OBJ_FLAG_PRESS_LOCK); }

// w, h in design units
static lv_obj_t* makeButton(lv_obj_t* parent, int w, int h, const char* text, const lv_font_t* font,
                            bool accent, lv_event_cb_t cb, void* user = nullptr) {
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  tapTarget(b);
  lv_obj_add_style(b, &stBtn, 0);
  if (accent) {
    lv_obj_add_style(b, &stBtnAccent, 0);
    lv_obj_add_style(b, &stAccentPressed, LV_STATE_PRESSED);
  } else {
    lv_obj_add_style(b, &stBtnPressed, LV_STATE_PRESSED);
  }
  lv_obj_set_size(b, S(w), S(h));
  lv_obj_t* l = lv_label_create(b);
  lv_obj_set_style_text_font(l, font, 0);
  lv_label_set_text(l, text);
  lv_obj_center(l);
  if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
  return b;
}

// 240 degree ring with the gap at the bottom (display only; see attachDial())
static lv_obj_t* makeRing(lv_obj_t* parent) {
  lv_obj_t* arc = lv_arc_create(parent);
  lv_obj_set_size(arc, S(232), S(232));
  lv_obj_center(arc);
  lv_arc_set_rotation(arc, 150);
  lv_arc_set_bg_angles(arc, 0, 240);
  lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_pad_all(arc, S(8), LV_PART_MAIN);
  lv_obj_set_style_arc_width(arc, S(12), LV_PART_MAIN);
  lv_obj_set_style_arc_color(arc, col(C_TRACK), LV_PART_MAIN);
  lv_obj_set_style_arc_rounded(arc, true, LV_PART_MAIN);
  lv_obj_set_style_arc_width(arc, S(12), LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
  lv_obj_add_style(arc, &stAccentArc, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(arc, col(C_TEXT), LV_PART_KNOB);
  lv_obj_set_style_bg_opa(arc, LV_OPA_COVER, LV_PART_KNOB);
  lv_obj_set_style_pad_all(arc, S(4), LV_PART_KNOB);
  lv_obj_set_style_shadow_width(arc, 0, LV_PART_KNOB);
  lv_obj_set_style_border_width(arc, 0, LV_PART_KNOB);
  return arc;
}

// Dial input for the number editor's ring:
//   - tap the ring to jump to that value
//   - drag to move it; while dragging the value can't leap, so if the finger
//     crosses the gap the value stays pinned at its end until the finger
//     comes back near it
static constexpr float DIAL_START = 150;   // screen degrees of the minimum end
static constexpr float DIAL_SPAN = 240;
static constexpr int DIAL_MAX_STEP_PCT = 15;

struct Dial {
  lv_obj_t* arc = nullptr;
  bool tracking = false;
  void (*changed)(int value) = nullptr;
  void (*released)() = nullptr;
};
static Dial editDial;

static int dialValueAt(const Dial& d, const lv_point_t& p, bool* onRing) {
  const float dx = p.x - (float)CX, dy = p.y - (float)CY;
  float rel = atan2f(dy, dx) * 180.0f / (float)PI - DIAL_START;
  while (rel < 0) rel += 360;
  while (rel >= 360) rel -= 360;
  const float dist = sqrtf(dx * dx + dy * dy);
  *onRing = dist >= S(86) && dist <= S(130) && (rel <= DIAL_SPAN + 10 || rel >= 350);
  const int lo = lv_arc_get_min_value(d.arc), hi = lv_arc_get_max_value(d.arc);
  if (rel > DIAL_SPAN) return (rel - DIAL_SPAN < (360 - DIAL_SPAN) / 2) ? hi : lo;   // in the gap: nearest end
  return lo + (int)lroundf(rel / DIAL_SPAN * (hi - lo));
}

static void onDialTouch(lv_event_t* e) {
  Dial& d = *static_cast<Dial*>(lv_event_get_user_data(e));
  const lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST || code == LV_EVENT_INDEV_RESET) {
    if (d.tracking && d.released) d.released();
    d.tracking = false;
    return;
  }
  lv_point_t p;
  lv_indev_get_point(lv_indev_active(), &p);
  bool onRing;
  const int v = dialValueAt(d, p, &onRing);
  const int cur = lv_arc_get_value(d.arc);
  if (code == LV_EVENT_PRESSED) {
    d.tracking = onRing;               // presses off the ring do nothing
    if (!d.tracking) return;
  } else {
    if (!d.tracking) return;
    const int range = lv_arc_get_max_value(d.arc) - lv_arc_get_min_value(d.arc);
    if (abs(v - cur) > range * DIAL_MAX_STEP_PCT / 100) return;   // a leap: hold until the finger comes back
  }
  if (v == cur) return;
  lv_arc_set_value(d.arc, v);
  if (d.changed) d.changed(v);
}

// A transparent full-screen layer just above the arc takes its touches.
// Call straight after makeRing() so later widgets stay on top of it.
static void attachDial(Dial& d, lv_obj_t* arc, void (*changed)(int), void (*released)()) {
  d.arc = arc;
  d.changed = changed;
  d.released = released;
  lv_obj_t* t = lv_obj_create(lv_obj_get_parent(arc));
  lv_obj_remove_style_all(t);
  lv_obj_set_size(t, LCD_W, LCD_H);
  lv_obj_center(t);
  lv_obj_remove_flag(t, LV_OBJ_FLAG_SCROLLABLE);
  const lv_event_code_t codes[] = { LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED,
                                    LV_EVENT_PRESS_LOST, LV_EVENT_INDEV_RESET };
  for (lv_event_code_t c : codes) lv_obj_add_event_cb(t, onDialTouch, c, &d);
}

// Swipe right = back. wait_release stops the swipe's lift-off also counting
// as a tap on whatever row it started on.
static bool swipedRight() {
  lv_indev_t* indev = lv_indev_active();
  if (lv_indev_get_gesture_dir(indev) != LV_DIR_RIGHT) return false;
  lv_indev_wait_release(indev);
  return true;
}

// ---------------------------------------------------------------------------
// Styles
// ---------------------------------------------------------------------------
static void initStyles() {
  lv_style_init(&stScreen);
  lv_style_set_bg_color(&stScreen, col(C_BG));
  lv_style_set_bg_opa(&stScreen, LV_OPA_COVER);
  lv_style_set_text_color(&stScreen, col(C_TEXT));
  lv_style_set_text_font(&stScreen, FONT_M);

  lv_style_init(&stBtn);
  lv_style_set_radius(&stBtn, LV_RADIUS_CIRCLE);
  lv_style_set_bg_color(&stBtn, col(C_BG));
  lv_style_set_bg_opa(&stBtn, LV_OPA_COVER);
  lv_style_set_border_color(&stBtn, col(C_LINE));
  lv_style_set_border_width(&stBtn, S(2));
  lv_style_set_text_color(&stBtn, col(C_TEXT));

  lv_style_init(&stBtnPressed);
  lv_style_set_bg_color(&stBtnPressed, col(C_PRESSED));

  lv_style_init(&stBtnAccent);          // colours set in applyAccent()
  lv_style_set_border_width(&stBtnAccent, 0);

  lv_style_init(&stAccentPressed);
  lv_style_set_opa(&stAccentPressed, LV_OPA_70);

  lv_style_init(&stBtnOn);              // timer running: white button, black icon
  lv_style_set_bg_color(&stBtnOn, col(C_TEXT));
  lv_style_set_text_color(&stBtnOn, col(C_BG));

  lv_style_init(&stAccentText);
  lv_style_init(&stAccentArc);

  lv_style_init(&stDim);
  lv_style_set_text_color(&stDim, col(C_DIM));
  lv_style_set_text_font(&stDim, FONT_S);
  lv_style_set_text_letter_space(&stDim, S(2));

  lv_style_init(&stRow);
  lv_style_set_radius(&stRow, S(14));
  lv_style_set_bg_color(&stRow, col(C_ROW));
  lv_style_set_bg_opa(&stRow, LV_OPA_COVER);
  lv_style_set_pad_hor(&stRow, S(14));
  lv_style_set_text_color(&stRow, col(C_TEXT));

  lv_style_init(&stRowPressed);
  lv_style_set_bg_color(&stRowPressed, col(C_PRESSED));

  lv_style_init(&stPill);
  lv_style_set_radius(&stPill, LV_RADIUS_CIRCLE);
  lv_style_set_border_color(&stPill, col(C_LINE));
  lv_style_set_border_width(&stPill, S(1));
  lv_style_set_pad_hor(&stPill, S(12));
  lv_style_set_pad_ver(&stPill, S(4));
}

static void applyAccent() {
  const lv_color_t a = col(accentRgb());
  lv_style_set_bg_color(&stBtnAccent, a);
  // Black icons on light accents, white on dark ones (e.g. deep blue)
  lv_style_set_text_color(&stBtnAccent, lv_color_luminance(a) > 140 ? col(C_BG) : col(C_TEXT));
  lv_style_set_text_color(&stAccentText, a);
  lv_style_set_arc_color(&stAccentArc, a);
  lv_obj_report_style_change(&stBtnAccent);
  lv_obj_report_style_change(&stAccentText);
  lv_obj_report_style_change(&stAccentArc);
}

// ---------------------------------------------------------------------------
// Home: the scale
// ---------------------------------------------------------------------------
static void openEditor(int field, lv_obj_t* returnTo);
static void openSettings(int focusPage = -1);

static uint32_t timerMs() {
  return tState == T_RUNNING ? millis() - tStart : tElapsed;
}

static void timerStart() {
  tState = T_RUNNING;
  tStart = millis();
  brew::started(scale::grams());
}

// Tap: start, stop, then reset
static void onTimerBtn(lv_event_t*) {
  switch (tState) {
    case T_IDLE:    timerStart(); break;
    case T_RUNNING: tElapsed = millis() - tStart; tState = T_STOPPED; break;
    case T_STOPPED: tElapsed = 0; tState = T_IDLE; brew::reset(); break;
  }
}

static void onTare(lv_event_t*) {
  const float before = scale::grams();
  scale::tare();
  brew::tared(before);
}

static void onGear(lv_event_t*) { openSettings(); }

static void openModes();
static void onPill(lv_event_t*) { openModes(); }

static void buildHome() {
  scrHome = makeScreen();

  arcHome = makeRing(scrHome);            // progress towards a target (ratio/recipe modes)
  lv_arc_set_range(arcHome, 0, 1000);
  lv_arc_set_value(arcHome, 0);
  lv_obj_set_style_opa(arcHome, LV_OPA_TRANSP, LV_PART_KNOB);

  // Recipe pours: where you should be by now, on the ring
  dotPace = lv_obj_create(scrHome);
  lv_obj_remove_style_all(dotPace);
  lv_obj_set_size(dotPace, S(14), S(14));
  lv_obj_set_style_radius(dotPace, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(dotPace, col(C_TEXT), 0);
  lv_obj_set_style_bg_opa(dotPace, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(dotPace, col(C_BG), 0);
  lv_obj_set_style_border_width(dotPace, S(3), 0);
  lv_obj_remove_flag(dotPace, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(dotPace, LV_OBJ_FLAG_HIDDEN);

  // Top line: the battery, or the dose and a pour's note while brewing
  lblTop = makeLabel(scrHome, FONT_S, "", 0, -84);
  lv_obj_set_style_text_color(lblTop, col(C_DIM), 0);

  // The mode (tap to change it), or the step while brewing
  lv_obj_t* pill = pillMode = lv_obj_create(scrHome);
  lv_obj_remove_style_all(pill);
  lv_obj_add_style(pill, &stPill, 0);
  lv_obj_set_style_bg_color(pill, col(C_PRESSED), LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_set_size(pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_remove_flag(pill, LV_OBJ_FLAG_SCROLLABLE);
  tapTarget(pill);
  lv_obj_set_ext_click_area(pill, S(8));
  lv_obj_add_event_cb(pill, onPill, LV_EVENT_CLICKED, nullptr);
  lv_obj_align(pill, LV_ALIGN_CENTER, 0, S(-60));
  lblMode = lv_label_create(pill);
  lv_obj_add_style(lblMode, &stDim, 0);
  lv_obj_set_style_text_color(lblMode, col(C_TEXT), 0);
  lv_label_set_text(lblMode, "SCALE");

  lblWeight = makeLabel(scrHome, fontWeight[0], "0.0", 0, -20);
  lblUnit = makeLabel(scrHome, FONT_S, "GRAMS", 0, 14);       // swaps with the flow rate while pouring
  lv_obj_add_style(lblUnit, &stDim, 0);
  lblFlow = makeLabel(scrHome, FONT_S, "", 0, 14);          // the flow rate, or an instruction
  lv_obj_add_style(lblFlow, &stAccentText, 0);
  lv_obj_set_style_text_letter_space(lblFlow, S(2), 0);

  // Brew time; past a recipe's end, the recipe's time and the time over: 2:20 +8
  lv_obj_t* timeRow = lv_obj_create(scrHome);
  lv_obj_remove_style_all(timeRow);
  lv_obj_set_size(timeRow, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(timeRow, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(timeRow, S(5), 0);
  lv_obj_remove_flag(timeRow, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_align(timeRow, LV_ALIGN_CENTER, 0, S(40));
  lblTime = makeLabel(timeRow, FONT_XL, "0:00", 0, 0);
  lblOver = makeLabel(timeRow, FONT_XL, "", 0, 0);
  lv_obj_add_style(lblOver, &stAccentText, 0);
  lv_obj_add_flag(lblOver, LV_OBJ_FLAG_HIDDEN);

  // Bottom row in the ring's gap: tare, timer, settings
  btnTare = makeButton(scrHome, 44, 44, "TARE", FONT_S, false, onTare);
  lv_obj_align(btnTare, LV_ALIGN_CENTER, -S(SIDE_X), S(76));

  btnTimer = makeButton(scrHome, PLAY_SMALL, PLAY_SMALL, LV_SYMBOL_PLAY, FONT_L, true, onTimerBtn);
  lv_obj_add_style(btnTimer, &stBtnOn, LV_STATE_CHECKED);
  lv_obj_align(btnTimer, LV_ALIGN_CENTER, 0, S(86));
  lblTimerBtn = lv_obj_get_child(btnTimer, 0);

  btnGear = makeButton(scrHome, 44, 44, LV_SYMBOL_SETTINGS, FONT_L, false, onGear);
  lv_obj_set_style_border_width(btnGear, 0, 0);
  lv_obj_set_style_text_color(btnGear, col(C_DIM), 0);
  lv_obj_align(btnGear, LV_ALIGN_CENTER, S(SIDE_X), S(76));
}

static void animSquare(void* o, int32_t v) { lv_obj_set_size((lv_obj_t*)o, v, v); }
static void animX(void* o, int32_t v) { lv_obj_set_x((lv_obj_t*)o, v); }
static void animateTo(lv_obj_t* o, lv_anim_exec_xcb_t cb, int32_t from, int32_t to) {
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, o);
  lv_anim_set_exec_cb(&a, cb);
  lv_anim_set_values(&a, from, to);
  lv_anim_set_duration(&a, 150);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_start(&a);
}

// Bigger start button while it waits (see PLAY_BIG)
static void setBigPlay(bool big) {
  static int state = -1;   // first call: no animation
  if (state == big) return;
  const bool animate = state >= 0;
  state = big;
  const int32_t size = S(big ? PLAY_BIG : PLAY_SMALL), side = S(big ? SIDE_X_BIG : SIDE_X);
  lv_obj_set_style_text_font(lblTimerBtn, big ? FONT_XL : FONT_L, 0);
  if (!animate) {
    lv_obj_set_size(btnTimer, size, size);
    lv_obj_set_x(btnTare, -side);
    lv_obj_set_x(btnGear, side);
    return;
  }
  animateTo(btnTimer, animSquare, lv_obj_get_width(btnTimer), size);
  animateTo(btnTare, animX, lv_obj_get_x_aligned(btnTare), -side);
  animateTo(btnGear, animX, lv_obj_get_x_aligned(btnGear), side);
}

static void fmtTime(char* buf, size_t n, uint32_t ms) {
  const unsigned s = ms / 1000;
  snprintf(buf, n, "%u:%02u", s / 60, s % 60);
}

// The weight in the largest font that fits
static void setWeightText(const char* text) {
  if (!strcmp(lv_label_get_text(lblWeight), text)) return;
  const lv_font_t* font = fontWeight[WEIGHT_FONTS - 1];
  for (lv_font_t* f : fontWeight)
    if (lv_text_get_width(text, strlen(text), f, 0) <= S(WEIGHT_MAX_W)) { font = f; break; }
  if (lv_obj_get_style_text_font(lblWeight, 0) != font) lv_obj_set_style_text_font(lblWeight, font, 0);
  lv_label_set_text(lblWeight, text);
}

// Text cut short with "..." to fit a width, in the label's font (whole characters only)
static constexpr int PILL_MAX_W = 140;   // design units: as wide as NO LOAD CELLS, the widest status
static void fitText(const char* in, char* out, size_t n, lv_obj_t* label, int32_t maxW) {
  const lv_font_t* font = lv_obj_get_style_text_font(label, 0);
  const int32_t space = lv_obj_get_style_text_letter_space(label, 0);
  snprintf(out, n, "%s", in);
  size_t len = strlen(out);
  if (lv_text_get_width(out, len, font, space) <= maxW) return;
  while (len > 0) {
    do len--; while (len > 0 && ((unsigned char)out[len] & 0xC0) == 0x80);   // back a whole character
    while (len > 0 && out[len - 1] == ' ') len--;
    if (len + 4 > n) continue;
    memcpy(out + len, "...", 4);
    if (lv_text_get_width(out, len + 3, font, space) <= maxW) return;
  }
  snprintf(out, n, "...");
}

// The recipe that recipe mode uses, re-read when the list or the choice changes
static Recipe curRecipe;
static bool haveRecipe = false;
static uint32_t recipesSeen = 0;
static int recipeIdxSeen = -1;

static const Recipe* currentRecipe() {
  if (recipesVersion() != recipesSeen || settings.recipeIdx != recipeIdxSeen) {
    recipesSeen = recipesVersion();
    recipeIdxSeen = settings.recipeIdx;
    const int n = recipesCount();
    haveRecipe = n > 0 && recipeGet(min(settings.recipeIdx, n - 1), &curRecipe);
  }
  return haveRecipe ? &curRecipe : nullptr;
}

static void batteryLine(char* buf, size_t n) {
  const int pct = power::batteryPct();
  if (pct < 0) {
    snprintf(buf, n, "%s", power::usbPower() ? LV_SYMBOL_USB : "");
  } else {
    const char* icon = pct > 80 ? LV_SYMBOL_BATTERY_FULL : pct > 55 ? LV_SYMBOL_BATTERY_3
                     : pct > 30 ? LV_SYMBOL_BATTERY_2 : pct > 10 ? LV_SYMBOL_BATTERY_1 : LV_SYMBOL_BATTERY_EMPTY;
    snprintf(buf, n, "%s%s %d%%", power::charging() ? LV_SYMBOL_CHARGE " " : "", icon, pct);
  }
}

// Text colour that changes with the guidance, set only when it changes
static void setTextColour(lv_obj_t* l, uint32_t rgb) {
  if (lv_color_to_u32(lv_obj_get_style_text_color(l, 0)) != lv_color_to_u32(col(rgb)))
    lv_obj_set_style_text_color(l, col(rgb), 0);
}

static void refreshHome() {
  char buf[32];
  const float grams = scale::grams(), flow = scale::flowGps();

  // Follow the brew. The auto timer starts on the first pour: in scale mode as set,
  // in ratio and recipe modes on the first pour of water after the coffee.
  uint32_t startAt = millis();
  const bool poured = brew::update(millis(), grams, scale::stable(), flow, &startAt);
  if (tState == T_IDLE) {
    bool start = false;
    if (settings.mode != MODE_SCALE) start = settings.autoTimer != AUTO_OFF && poured;
    else if (settings.autoTimer == AUTO_AFTER_COFFEE) start = poured;
    else if (settings.autoTimer == AUTO_ON_POUR && flow > 1.0f && grams > 2.0f) {
      start = true;
      startAt = millis();
    }
    if (start) {
      tState = T_RUNNING;
      tStart = startAt;
      brew::started(grams);
    }
  }

  GuideIn in = {};
  in.mode = settings.mode;
  in.autoTimer = settings.autoTimer;
  in.ratio = settings.ratioX10 / 10.0f;
  in.recipe = settings.mode == MODE_RECIPE ? currentRecipe() : nullptr;
  in.phase = brew::phase();
  in.doseG = brew::doseG();
  in.grams = grams;
  in.waterG = brew::waterG(grams);
  in.timer = tState == T_IDLE ? TIMER_IDLE : tState == T_RUNNING ? TIMER_RUNNING : TIMER_STOPPED;
  in.elapsedMs = timerMs();
  GuideOut gd;
  guide(in, &gd);

  // Pill: problems with the load cells take over
  const bool noCells = cells::present() == 0;
  const char* problem = noCells ? "NO LOAD CELLS" : cells::overloaded() ? "OVERLOAD"
                      : !cells::calibrated() ? "UNCALIBRATED" : nullptr;
  char pill[sizeof gd.pill + 4];
  fitText(problem ? problem : gd.pill, pill, sizeof pill, lblMode, S(PILL_MAX_W));
  setText(lblMode, pill);

  // Weight, to the chosen resolution, never "-0.0"
  const float step = settings.decimals == 0 ? 1.0f : settings.decimals == 1 ? 0.1f : 0.01f;
  float g = roundf(gd.bigG / step) * step;
  if (fabsf(g) < step / 2) g = 0.0f;
  snprintf(buf, sizeof buf, "%.*f", settings.decimals, g);
  setWeightText(noCells ? "---" : buf);

  // Caption: the guidance, or GRAMS (the flow rate while pouring)
  const char* caption = "GRAMS";
  bool accent = false;
  if (gd.caption[0]) {
    caption = gd.caption;
    accent = gd.captionAccent;
  } else if (flow > 0.2f) {
    snprintf(buf, sizeof buf, "%.1f g/s", flow);
    caption = buf;
    accent = true;
  }
  setText(accent ? lblFlow : lblUnit, caption);
  lv_obj_update_flag(lblFlow, LV_OBJ_FLAG_HIDDEN, !accent);
  lv_obj_update_flag(lblUnit, LV_OBJ_FLAG_HIDDEN, accent);

  const bool countOver = gd.over && settings.overtime == OVERTIME_COUNT_UP;
  fmtTime(buf, sizeof buf, countOver ? gd.endS * 1000u : timerMs());
  setText(lblTime, buf);
  if (countOver) {
    const unsigned s = (timerMs() - gd.endS * 1000u) / 1000;
    if (s < 60) snprintf(buf, sizeof buf, "+%u", s);
    else snprintf(buf, sizeof buf, "+%u:%02u", s / 60, s % 60);
    setText(lblOver, buf);
  }
  lv_obj_update_flag(lblOver, LV_OBJ_FLAG_HIDDEN, !countOver);
  lv_obj_set_state(btnTimer, LV_STATE_CHECKED, tState == T_RUNNING);
  setText(lblTimerBtn, tState == T_IDLE ? LV_SYMBOL_PLAY : tState == T_RUNNING ? LV_SYMBOL_PAUSE : LV_SYMBOL_REFRESH);
  setBigPlay(tState == T_IDLE && !in.recipe);

  // Top line: the guide's (the dose, a pour's note), else the battery
  if (gd.top[0]) setText(lblTop, gd.top);
  else {
    batteryLine(buf, sizeof buf);
    setText(lblTop, buf);
  }
  setTextColour(lblTop, gd.topAccent ? accentRgb() : C_DIM);

  // Ring: progress through the pour (accent) or the wait (grey), and the pace marker
  if (lv_arc_get_value(arcHome) != LV_MAX(gd.ring, 0)) lv_arc_set_value(arcHome, LV_MAX(gd.ring, 0));
  static bool ringGrey = false;
  if (gd.ringTime != ringGrey) {
    ringGrey = gd.ringTime;
    if (ringGrey) lv_obj_set_style_arc_color(arcHome, col(C_DIM), LV_PART_INDICATOR);
    else lv_obj_remove_local_style_prop(arcHome, LV_STYLE_ARC_COLOR, LV_PART_INDICATOR);
  }
  lv_obj_update_flag(dotPace, LV_OBJ_FLAG_HIDDEN, gd.pace < 0);
  if (gd.pace >= 0) {
    const float a = (DIAL_START + DIAL_SPAN * gd.pace / 1000.0f) * (float)PI / 180.0f;
    const int32_t r = S(102), d = S(14);   // the middle of the ring's track
    const int32_t x = CX + (int32_t)lroundf(r * cosf(a)) - d / 2, y = CY + (int32_t)lroundf(r * sinf(a)) - d / 2;
    if (lv_obj_get_x(dotPace) != x || lv_obj_get_y(dotPace) != y) lv_obj_set_pos(dotPace, x, y);
  }
}

static void goHome() {
  displaySetBrightness(settings.brightness);   // undo any brightness preview
  curPage = -1;
  showScreen(scrHome);
}

// ---------------------------------------------------------------------------
// Settings: a list of groups, each opening its own page
// ---------------------------------------------------------------------------
enum ItemKind { IK_NUM, IK_CHOICE, IK_ACCENT, IK_ACT_RESET, IK_ACT_CAL, IK_BACK, IK_INFO, IK_BATTERY, IK_CELLS, IK_PAGE };

struct MenuItem {
  ItemKind kind;
  int field = 0;                         // NumField or ChoiceField id, or page index for IK_PAGE
  const char* label = nullptr;
  lv_obj_t* value = nullptr;
};

static MenuItem scaleItems[] = {
  { IK_CHOICE,  C_AUTOTIMER },
  { IK_CHOICE,  C_OVERTIME },
  { IK_CHOICE,  C_RESOLUTION },
  { IK_NUM,     F_RATIO },
  { IK_ACT_CAL, 0, "Calibrate" },
};
static MenuItem displayItems[] = {
  { IK_ACCENT, 0, "Accent" },
  { IK_NUM,    F_BRIGHTNESS },
  { IK_NUM,    F_SLEEP },
};
static MenuItem systemItems[] = {
  { IK_BATTERY,   0, "Battery" },
  { IK_CELLS,     0, "Load cells" },
  { IK_ACT_RESET, 0, "Reset settings" },
  { IK_INFO,      0, "Firmware v" FIRMWARE_VERSION },
};

struct MenuPage {
  const char* title;
  const char* hint;            // shown under the title in the group list
  MenuItem* items;
  int count;
  lv_obj_t* scr;
  lv_obj_t* list;
};
#define MENU_PAGE(title, hint, items) { title, hint, items, (int)(sizeof(items) / sizeof(items[0])), nullptr, nullptr }
static MenuPage pages[] = {
  MENU_PAGE("Scale",   "Ratio, calibrate",   scaleItems),
  MENU_PAGE("Display", "Colour, sleep",      displayItems),
  MENU_PAGE("System",  "Battery, reset",     systemItems),
};
static constexpr int PAGE_COUNT = sizeof(pages) / sizeof(pages[0]);
static MenuItem pageLinks[PAGE_COUNT];
static MenuItem backItem = { IK_BACK, 0, LV_SYMBOL_LEFT "  Back" };
static constexpr uint32_t FIRST_ROW = 2;   // list children: header, Back, then rows

static void openAccent();
static void openConfirm();
static void openCal();
static void openPage(int page);

// e.g. "A B C" + tick when calibrated, or "A C" if one is missing
static void cellsText(char* buf, size_t n) {
  const uint8_t m = cells::present();
  size_t len = 0;
  buf[0] = 0;
  for (int i = 0; i < CELL_COUNT; i++)
    if (m & (1 << i)) len += snprintf(buf + len, n - len, "%s%c", len ? " " : "", 'A' + i);
  if (!m) snprintf(buf, n, "None");
  else if (cells::calibrated()) snprintf(buf + len, n - len, " " LV_SYMBOL_OK);
}

static void batteryText(char* buf, size_t n) {
  const int pct = power::batteryPct();
  if (pct < 0) snprintf(buf, n, "%s", power::usbPower() ? "USB" : "None");
  else snprintf(buf, n, "%d%%%s", pct, power::charging() ? " +" : "");
}

static void refreshMenuValues() {
  char buf[24];
  for (int p = 0; p < PAGE_COUNT; p++) {
    for (int i = 0; i < pages[p].count; i++) {
      MenuItem& m = pages[p].items[i];
      if (!m.value) continue;
      switch (m.kind) {
        case IK_NUM:     fmtField(buf, sizeof buf, m.field, settings.*(NUM_FIELDS[m.field].field), true); break;
        case IK_CHOICE: {
          const ChoiceField& c = CHOICE_FIELDS[m.field];
          snprintf(buf, sizeof buf, "%s", c.names[settings.*(c.field)]);
          break;
        }
        case IK_BATTERY: batteryText(buf, sizeof buf); break;
        case IK_CELLS:   cellsText(buf, sizeof buf); break;
        default: continue;
      }
      setText(m.value, buf);
    }
  }
}

// Fade rows towards the top and bottom of the round screen
static void fadeRows(lv_obj_t* list) {
  lv_area_t la;
  lv_obj_get_coords(list, &la);
  const int32_t cy = (la.y1 + la.y2) / 2;
  const int32_t far = S(115);
  const uint32_t n = lv_obj_get_child_count(list);
  for (uint32_t i = 0; i < n; i++) {
    lv_obj_t* c = lv_obj_get_child(list, i);
    lv_area_t a;
    lv_obj_get_coords(c, &a);
    const int32_t d = LV_ABS((a.y1 + a.y2) / 2 - cy);
    const int32_t opa = d >= far ? 30 : 255 - d * 225 / far;
    lv_obj_set_style_opa(c, (lv_opa_t)opa, 0);
  }
}

// Scroll a list so one of its rows sits in the middle of the screen
static void centreOn(lv_obj_t* list, uint32_t childIndex) {
  lv_obj_update_layout(list);
  lv_obj_scroll_to_y(list, 0, LV_ANIM_OFF);
  lv_obj_update_layout(list);
  lv_obj_t* c = lv_obj_get_child(list, childIndex);
  if (c) {
    lv_area_t la, ca;
    lv_obj_get_coords(list, &la);
    lv_obj_get_coords(c, &ca);
    lv_obj_scroll_to_y(list, (ca.y1 + ca.y2) / 2 - (la.y1 + la.y2) / 2, LV_ANIM_OFF);
  }
  fadeRows(list);
}

static void onMenuScroll(lv_event_t* e) {
  guardInput(GUARD_SCROLL_MS);
  fadeRows(lv_event_get_current_target_obj(e));
}

// Back from a page goes to the group list; back from the group list goes home
static void menuBack() {
  if (curPage < 0) goHome();
  else openSettings(curPage);
}

// Tap a choice row: step to its next option
static void nextChoice(int id) {
  const ChoiceField& c = CHOICE_FIELDS[id];
  int& v = settings.*(c.field);
  v = (v + 1) % c.count;
  settingsSave();
  if (id == C_RESOLUTION) scale::setResolution(settings.decimals);
  refreshMenuValues();
}

static void onMenuClick(lv_event_t* e) {
  MenuItem* m = static_cast<MenuItem*>(lv_event_get_user_data(e));
  switch (m->kind) {
    case IK_BACK:      menuBack(); break;
    case IK_PAGE:      openPage(m->field); break;
    case IK_NUM:       openEditor(m->field, pages[curPage].scr); break;
    case IK_CHOICE:    nextChoice(m->field); break;
    case IK_ACCENT:    openAccent(); break;
    case IK_ACT_RESET: openConfirm(); break;
    case IK_ACT_CAL:   openCal(); break;
    default: break;
  }
}

static void onMenuGesture(lv_event_t*) {
  if (swipedRight()) menuBack();
}

static lv_obj_t* makeMenu(lv_obj_t** listOut) {
  lv_obj_t* scr = makeScreen();
  lv_obj_add_event_cb(scr, onMenuGesture, LV_EVENT_GESTURE, nullptr);

  lv_obj_t* list = lv_obj_create(scr);
  lv_obj_remove_style_all(list);
  lv_obj_set_size(list, LCD_W, LCD_H);
  lv_obj_center(list);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_ver(list, S(100), 0);
  lv_obj_set_style_pad_row(list, S(6), 0);
  lv_obj_set_scroll_dir(list, LV_DIR_VER);
  lv_obj_set_scroll_snap_y(list, LV_SCROLL_SNAP_CENTER);
  lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);
  lv_obj_add_event_cb(list, onMenuScroll, LV_EVENT_SCROLL, nullptr);
  *listOut = list;
  return scr;
}

static void addLabel(lv_obj_t* list, const char* text, bool header) {
  lv_obj_t* l = lv_label_create(list);
  lv_obj_add_style(l, &stDim, 0);
  lv_label_set_text(l, text);
  lv_obj_remove_flag(l, LV_OBJ_FLAG_SNAPPABLE);
  if (!header) lv_obj_set_style_text_letter_space(l, 0, 0);
}

static void addRow(lv_obj_t* list, MenuItem& m) {
  if (m.kind == IK_NUM) m.label = NUM_FIELDS[m.field].title;
  if (m.kind == IK_CHOICE) m.label = CHOICE_FIELDS[m.field].title;
  if (m.kind == IK_INFO) { addLabel(list, m.label, false); return; }

  lv_obj_t* row = lv_button_create(list);
  tapTarget(row);
  lv_obj_remove_style_all(row);
  lv_obj_add_style(row, &stRow, 0);
  lv_obj_add_style(row, &stRowPressed, LV_STATE_PRESSED);
  // A choice whose longest option won't fit beside its name goes underneath it
  bool twoLine = false;
  if (m.kind == IK_CHOICE) {
    const ChoiceField& c = CHOICE_FIELDS[m.field];
    int32_t widest = 0;
    for (int i = 0; i < c.count; i++) widest = LV_MAX(widest, lv_text_get_width(c.names[i], strlen(c.names[i]), FONT_M, 0));
    twoLine = lv_text_get_width(m.label, strlen(m.label), FONT_M, 0) + widest + S(12) > S(184 - 2 * 14);
  }
  lv_obj_set_size(row, S(184), S(m.kind == IK_PAGE || twoLine ? 54 : 40));
  lv_obj_add_event_cb(row, onMenuClick, LV_EVENT_CLICKED, &m);

  lv_obj_t* name = lv_label_create(row);
  lv_label_set_text(name, m.label);

  if (m.kind == IK_PAGE) {     // group: title, hint underneath, chevron
    lv_obj_align(name, LV_ALIGN_TOP_LEFT, 0, S(8));
    lv_obj_t* hint = lv_label_create(row);
    lv_obj_add_style(hint, &stDim, 0);
    lv_obj_set_style_text_letter_space(hint, 0, 0);
    lv_label_set_text(hint, pages[m.field].hint);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_LEFT, 0, -S(8));
    lv_obj_t* chev = lv_label_create(row);
    lv_obj_add_style(chev, &stAccentText, 0);
    lv_label_set_text(chev, LV_SYMBOL_RIGHT);
    lv_obj_align(chev, LV_ALIGN_RIGHT_MID, 0, 0);
    return;
  }

  if (m.kind == IK_BACK || m.kind == IK_ACT_RESET || m.kind == IK_ACT_CAL) {
    lv_obj_center(name);
    if (m.kind == IK_ACT_CAL) lv_obj_add_style(name, &stAccentText, 0);
    return;
  }
  if (twoLine) {
    lv_obj_align(name, LV_ALIGN_TOP_LEFT, 0, S(4));
    m.value = lv_label_create(row);
    lv_obj_add_style(m.value, &stAccentText, 0);
    lv_obj_align(m.value, LV_ALIGN_BOTTOM_LEFT, 0, -S(4));
    return;
  }
  lv_obj_align(name, LV_ALIGN_LEFT_MID, 0, 0);

  if (m.kind == IK_ACCENT) {
    lv_obj_t* sw = lv_obj_create(row);
    lv_obj_remove_style_all(sw);
    lv_obj_add_style(sw, &stBtn, 0);
    lv_obj_add_style(sw, &stBtnAccent, 0);
    lv_obj_set_size(sw, S(18), S(18));
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_remove_flag(sw, LV_OBJ_FLAG_CLICKABLE);
    return;
  }

  m.value = lv_label_create(row);
  lv_obj_add_style(m.value, &stAccentText, 0);
  lv_obj_align(m.value, LV_ALIGN_RIGHT_MID, 0, 0);
}

static void buildSettings() {
  scrSettings = makeMenu(&settingsList);
  addLabel(settingsList, "SETTINGS", true);
  addRow(settingsList, backItem);
  for (int p = 0; p < PAGE_COUNT; p++) {
    pageLinks[p] = { IK_PAGE, p, pages[p].title };
    addRow(settingsList, pageLinks[p]);
  }

  for (int p = 0; p < PAGE_COUNT; p++) {
    MenuPage& pg = pages[p];
    pg.scr = makeMenu(&pg.list);
    char title[24];
    upperCopy(title, sizeof title, pg.title);
    addLabel(pg.list, title, true);
    addRow(pg.list, backItem);
    for (int i = 0; i < pg.count; i++) addRow(pg.list, pg.items[i]);
  }
  refreshMenuValues();
}

// Group list, with the group we came from (or the first one) in the middle
static void openSettings(int focusPage) {
  curPage = -1;
  showScreen(scrSettings);
  centreOn(settingsList, FIRST_ROW + (focusPage < 0 ? 0 : focusPage));
}

static void openPage(int page) {
  curPage = page;
  refreshMenuValues();
  showScreen(pages[page].scr);
  centreOn(pages[page].list, FIRST_ROW);
}

// Back to the page an editor or picker was opened from
static void backToMenu() {
  if (curPage < 0) { openSettings(-1); return; }
  refreshMenuValues();
  showScreen(pages[curPage].scr);
  lv_obj_update_layout(pages[curPage].list);
  fadeRows(pages[curPage].list);
}

// ---------------------------------------------------------------------------
// Mode picker (tap the pill on the home screen): scale, ratio, or one of the recipes
// ---------------------------------------------------------------------------
#define BULLET "\xE2\x80\xA2"
static constexpr intptr_t PICK_PHONE = -3, PICK_SCALE = -2, PICK_RATIO = -1;   // otherwise a recipe's index

static void openPhone();

static void onModePick(lv_event_t* e) {
  const intptr_t pick = (intptr_t)lv_event_get_user_data(e);
  if (pick == PICK_PHONE) {
    openPhone();
    return;
  }
  if (pick == PICK_SCALE) settings.mode = MODE_SCALE;
  else if (pick == PICK_RATIO) settings.mode = MODE_RATIO;
  else {
    settings.mode = MODE_RECIPE;
    settings.recipeIdx = (int)pick;
  }
  settingsSave();
  goHome();
}

// A row: title, and one or two lines of hint under it
static void addModeRow(const char* title, const char* hint, bool current, intptr_t pick) {
  lv_obj_t* row = lv_button_create(modesList);
  tapTarget(row);
  lv_obj_remove_style_all(row);
  lv_obj_add_style(row, &stRow, 0);
  lv_obj_add_style(row, &stRowPressed, LV_STATE_PRESSED);
  lv_obj_set_size(row, S(184), S(strchr(hint, '\n') ? 72 : 54));
  lv_obj_add_event_cb(row, onModePick, LV_EVENT_CLICKED, (void*)pick);
  lv_obj_t* name = lv_label_create(row);
  char shown[72];
  fitText(title, shown, sizeof shown, name, S(184 - 2 * 14 - (current ? 20 : 0)));   // a long name ends in "...", clear of the tick
  lv_label_set_text(name, shown);
  lv_obj_align(name, LV_ALIGN_TOP_LEFT, 0, S(8));
  lv_obj_t* h = lv_label_create(row);
  lv_obj_add_style(h, &stDim, 0);
  lv_obj_set_style_text_letter_space(h, 0, 0);
  lv_label_set_text(h, hint);
  lv_obj_align(h, LV_ALIGN_BOTTOM_LEFT, 0, -S(8));
  if (current) {
    lv_obj_t* tick = lv_label_create(row);
    lv_obj_add_style(tick, &stAccentText, 0);
    lv_label_set_text(tick, LV_SYMBOL_OK);
    lv_obj_align(tick, LV_ALIGN_RIGHT_MID, 0, 0);
  }
}

// Rebuilt each time, so recipes added over USB show up
static void openModes() {
  lv_obj_clean(modesList);
  addLabel(modesList, "MODE", true);
  addRow(modesList, backItem);
  addModeRow("Scale", "Weight and timer", settings.mode == MODE_SCALE, PICK_SCALE);
  char hint[96];
  snprintf(hint, sizeof hint, "1:%.1f " BULLET " set in Settings", settings.ratioX10 / 10.0f);
  addModeRow("Ratio", hint, settings.mode == MODE_RATIO, PICK_RATIO);
  int focus = settings.mode == MODE_SCALE ? 0 : 1;
  const int n = recipesCount();
  for (int i = 0; i < n; i++) {
    Recipe r;
    if (!recipeGet(i, &r)) continue;
    char raw[64], title[64], sub[48];
    recipeShortTitle(r, raw, sizeof raw);
    screenText(raw, title, sizeof title);
    recipeSubtitle(r, raw, sizeof raw);
    screenText(raw, sub, sizeof sub);
    PlanStep p[RECIPE_MAX_STEPS];
    const int k = planRecipe(r, p, RECIPE_MAX_STEPS);
    const unsigned s = k ? p[k - 1].end : 0;
    snprintf(hint, sizeof hint, "%s%s%.0f g " BULLET " %u:%02u " BULLET " 1:%.1f", sub, sub[0] ? "\n" : "",
             recipeWater(r), s / 60, s % 60, recipeRatio(r));
    const bool current = settings.mode == MODE_RECIPE && i == min(settings.recipeIdx, n - 1);
    addModeRow(title, hint, current, i);
    if (current) focus = 2 + i;
  }
  snprintf(hint, sizeof hint, LV_SYMBOL_BLUETOOTH " %d of %d saved", n, MAX_RECIPES);
  addModeRow("Add from phone", hint, false, PICK_PHONE);
  showScreen(scrModes);
  centreOn(modesList, FIRST_ROW + focus);
}

static void buildModes() { scrModes = makeMenu(&modesList); }

// ---------------------------------------------------------------------------
// Phone: Bluetooth on while this screen is open, for adding recipes from a phone
// ---------------------------------------------------------------------------
static void refreshPhone() {
  const phonelink::State s = phonelink::state();
  setText(lblPhoneStatus, s == phonelink::CONNECTED ? "Phone connected"
                        : s == phonelink::FAILED    ? "Bluetooth didn't start"
                                                    : "Waiting for phone");
  setTextColour(lblPhoneIcon, s == phonelink::CONNECTED ? accentRgb() : C_DIM);
  char buf[72];
  if (phonelink::lastReply()[0]) snprintf(buf, sizeof buf, "%s", phonelink::lastReply());
  else snprintf(buf, sizeof buf, "%d of %d recipes saved", recipesCount(), MAX_RECIPES);
  setText(lblPhoneInfo, buf);
}

static void openPhone() {
  phonelink::start();
  showScreen(scrPhone);
  refreshPhone();
}

// Bluetooth off, back to the list (with any new recipes in it)
static void closePhone() {
  phonelink::stop();
  openModes();
}

static void onPhoneDone(lv_event_t*) { closePhone(); }

static void onPhoneGesture(lv_event_t*) {
  if (swipedRight()) closePhone();
}

static void buildPhone() {
  scrPhone = makeScreen();
  lv_obj_add_event_cb(scrPhone, onPhoneGesture, LV_EVENT_GESTURE, nullptr);
  lv_obj_t* title = makeLabel(scrPhone, FONT_S, "PHONE", 0, -90);
  lv_obj_add_style(title, &stDim, 0);
  lblPhoneIcon = makeLabel(scrPhone, FONT_XL, LV_SYMBOL_BLUETOOTH, 0, -62);
  lblPhoneStatus = makeLabel(scrPhone, FONT_M, "", 0, -32);
  lv_obj_t* how = makeLabel(scrPhone, FONT_S, "Open the recipe page\nand tap Connect", 0, 2);
  lv_obj_set_style_text_color(how, col(C_DIM), 0);
  lv_obj_set_style_text_align(how, LV_TEXT_ALIGN_CENTER, 0);
  lblPhoneInfo = makeLabel(scrPhone, FONT_S, "", 0, 36);
  lv_obj_add_style(lblPhoneInfo, &stAccentText, 0);
  lv_obj_set_width(lblPhoneInfo, S(180));
  lv_label_set_long_mode(lblPhoneInfo, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(lblPhoneInfo, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_t* done = makeButton(scrPhone, 50, 50, LV_SYMBOL_OK, FONT_L, true, onPhoneDone);
  lv_obj_align(done, LV_ALIGN_CENTER, 0, S(86));
}

// ---------------------------------------------------------------------------
// Number editor (ring + / - and done)
// ---------------------------------------------------------------------------
static void edSet(int v, bool moveArc) {
  const NumField& f = NUM_FIELDS[edField];
  v = constrain(v, f.min, f.max);
  v = f.min + ((v - f.min + f.step / 2) / f.step) * f.step;
  if (v > f.max) v = f.max;
  edVal = v;
  if (moveArc) lv_arc_set_value(edArc, v);
  char buf[16];
  fmtField(buf, sizeof buf, edField, v, false);
  setText(edValue, buf);
  if (edField == F_BRIGHTNESS) displaySetBrightness(v);   // live preview
}

static void onEdStep(lv_event_t* e) {
  const int dir = (int)(intptr_t)lv_event_get_user_data(e);
  const lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_PRESSED) { edRepeat = 0; return; }
  int mult = 1;
  if (code == LV_EVENT_LONG_PRESSED_REPEAT) mult = (++edRepeat > 15) ? 10 : 1;
  edSet(edVal + dir * mult * NUM_FIELDS[edField].step, true);
}

static void calShow();

static void edLeave() {
  displaySetBrightness(settings.brightness);   // drop the preview if cancelled
  if (edReturn == scrHome) goHome();
  else if (edReturn == scrCal) { calShow(); showScreen(scrCal); }
  else backToMenu();
}

static void onEdDone(lv_event_t*) {
  settings.*(NUM_FIELDS[edField].field) = edVal;
  settingsSave();
  edLeave();
}

static void onEdGesture(lv_event_t*) {
  if (editDial.tracking) return;   // dragging the ring sideways isn't a swipe
  if (swipedRight()) edLeave();    // cancel
}

static void buildEditor() {
  scrEdit = makeScreen();
  lv_obj_add_event_cb(scrEdit, onEdGesture, LV_EVENT_GESTURE, nullptr);

  edArc = makeRing(scrEdit);
  attachDial(editDial, edArc, [](int v) { edSet(v, false); }, [] { lv_arc_set_value(edArc, edVal); });

  edTitle = makeLabel(scrEdit, FONT_S, "", 0, -62);
  lv_obj_add_style(edTitle, &stDim, 0);
  edValue = makeLabel(scrEdit, fontValue, "", 0, -22);
  edUnit = makeLabel(scrEdit, FONT_S, "", 0, 12);
  lv_obj_add_style(edUnit, &stDim, 0);

  for (int i = 0; i < 2; i++) {
    const int dir = i ? 1 : -1;
    lv_obj_t* b = makeButton(scrEdit, 40, 40, i ? LV_SYMBOL_PLUS : LV_SYMBOL_MINUS, FONT_M, false, nullptr);
    lv_obj_align(b, LV_ALIGN_CENTER, S(dir * 40), S(52));
    void* ud = (void*)(intptr_t)dir;
    lv_obj_add_event_cb(b, onEdStep, LV_EVENT_PRESSED, ud);
    lv_obj_add_event_cb(b, onEdStep, LV_EVENT_SHORT_CLICKED, ud);
    lv_obj_add_event_cb(b, onEdStep, LV_EVENT_LONG_PRESSED_REPEAT, ud);
  }

  lv_obj_t* done = makeButton(scrEdit, 40, 40, LV_SYMBOL_OK, FONT_M, true, onEdDone);
  lv_obj_align(done, LV_ALIGN_CENTER, 0, S(92));
}

static void openEditor(int field, lv_obj_t* returnTo) {
  edField = field;
  edReturn = returnTo;
  const NumField& f = NUM_FIELDS[field];
  char buf[24];
  upperCopy(buf, sizeof buf, f.title);
  lv_label_set_text(edTitle, buf);
  lv_label_set_text(edUnit, unitLong(field));
  lv_arc_set_range(edArc, f.min, f.max);
  edSet(settings.*(f.field), true);
  showScreen(scrEdit);
}

// ---------------------------------------------------------------------------
// Accent colour picker: hue ring around the edge, saturation arc inside it
// (white on the left, full colour on the right), tap the centre to confirm.
// Angles are screen degrees: 0 = 3 o'clock, increasing clockwise.
// ---------------------------------------------------------------------------
static constexpr int HUE_R = S(105);   // centre line of the hue ring
static constexpr int HUE_W = S(22);    // hue ring thickness
static constexpr int SAT_R = S(78);    // centre line of the saturation arc
static constexpr int SAT_W = S(14);
static constexpr float SAT_A0 = 145;   // white end (bottom left)
static constexpr float SAT_A1 = 35;    // full colour end (bottom right)
enum { PICK_NONE, PICK_HUE, PICK_SAT };

static int pickMode = PICK_NONE;
static int prevHue = 0, prevSat = 0;
static lv_obj_t *acWheel, *acHueKnob, *acSatKnob, *acHex;

static float degNorm(float d) {
  while (d < 0) d += 360;
  while (d >= 360) d -= 360;
  return d;
}

static float hueToDeg(int hue) { return degNorm(hue - 90.0f); }   // red at the top
static float satToDeg(int sat) { return SAT_A0 - (SAT_A0 - SAT_A1) * sat / 100.0f; }

static void polar(float r, float deg, int32_t* x, int32_t* y) {
  const float a = deg * (float)PI / 180.0f;
  *x = (int32_t)lroundf(r * cosf(a));
  *y = (int32_t)lroundf(r * sinf(a));
}

// The rings are drawn as many small overlapping dots: each is a tiny draw
// task, which is far cheaper than gradient or arc-segment drawing.
static void drawDot(lv_layer_t* layer, lv_draw_rect_dsc_t* d, int32_t cx, int32_t cy,
                    float r, float deg, int size) {
  int32_t x, y;
  polar(r, deg, &x, &y);
  lv_area_t a = { cx + x - size / 2, cy + y - size / 2, cx + x - size / 2 + size - 1, cy + y - size / 2 + size - 1 };
  const lv_area_t& clip = layer->_clip_area;   // skip dots outside the band being rendered
  if (a.x2 < clip.x1 || a.x1 > clip.x2 || a.y2 < clip.y1 || a.y1 > clip.y2) return;
  lv_draw_rect(layer, d, &a);
}

static void satArea(lv_area_t* a) {   // screen area covered by the saturation arc
  int32_t x, y;
  polar(SAT_R, SAT_A1, &x, &y);
  const int pad = SAT_W / 2 + 2;
  a->x1 = CX - x - pad;
  a->x2 = CX + x + pad;
  a->y1 = CY + y - pad;
  a->y2 = CY + SAT_R + pad;
}

static void onWheelDraw(lv_event_t* e) {
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t c;
  lv_obj_get_coords(lv_event_get_target_obj(e), &c);
  const int32_t cx = (c.x1 + c.x2 + 1) / 2;
  const int32_t cy = (c.y1 + c.y2 + 1) / 2;

  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.radius = LV_RADIUS_CIRCLE;
  d.bg_opa = LV_OPA_COVER;

  const int hueDots = 168 * LCD_W / 240;
  for (int i = 0; i < hueDots; i++) {
    const int hue = i * 360 / hueDots;
    d.bg_color = col(hsvToRgb(hue, 100, 100));
    drawDot(layer, &d, cx, cy, HUE_R, hueToDeg(hue), HUE_W);
  }

  const int satDots = 40 * LCD_W / 240;
  for (int i = 0; i <= satDots; i++) {
    const int sat = i * 100 / satDots;
    d.bg_color = col(hsvToRgb(settings.accentHue, sat, 100));
    drawDot(layer, &d, cx, cy, SAT_R, satToDeg(sat), SAT_W);
  }
}

static void placeKnobs() {
  int32_t x, y;
  polar(HUE_R, hueToDeg(settings.accentHue), &x, &y);
  lv_obj_align(acHueKnob, LV_ALIGN_CENTER, x, y);
  lv_obj_set_style_bg_color(acHueKnob, col(hsvToRgb(settings.accentHue, 100, 100)), 0);
  polar(SAT_R, satToDeg(settings.accentSat), &x, &y);
  lv_obj_align(acSatKnob, LV_ALIGN_CENTER, x, y);
  lv_obj_set_style_bg_color(acSatKnob, col(accentRgb()), 0);
}

static void refreshAccentPicker() {
  placeKnobs();
  char buf[12];
  snprintf(buf, sizeof buf, "#%06lX", (unsigned long)accentRgb());
  setText(acHex, buf);
}

// Which control (if any) a screen point is on
static int pickAt(const lv_point_t& p, float* deg) {
  const float dx = p.x - (float)CX, dy = p.y - (float)CY;
  const float dist = sqrtf(dx * dx + dy * dy);
  *deg = degNorm(atan2f(dy, dx) * 180.0f / (float)PI);
  if (dist >= S(90) && dist <= S(130)) return PICK_HUE;
  if (dist >= S(60) && dist < S(90) && *deg >= SAT_A1 - 15 && *deg <= SAT_A0 + 15) return PICK_SAT;
  return PICK_NONE;
}

static void onWheelTouch(lv_event_t* e) {
  const lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST || code == LV_EVENT_INDEV_RESET) {
    pickMode = PICK_NONE;
    return;
  }
  lv_point_t p;
  lv_indev_get_point(lv_indev_active(), &p);
  float deg;
  const int at = pickAt(p, &deg);
  if (code == LV_EVENT_PRESSED) pickMode = at;   // a drag stays on the control it started on

  if (pickMode == PICK_HUE) {
    const int hue = (int)lroundf(degNorm(deg + 90.0f)) % 360;
    if (hue == settings.accentHue) return;
    settings.accentHue = hue;
    lv_area_t a;
    satArea(&a);
    lv_obj_invalidate_area(acWheel, &a);   // the saturation arc follows the hue
  } else if (pickMode == PICK_SAT) {
    float t;
    if (deg >= SAT_A1 && deg <= SAT_A0) t = (SAT_A0 - deg) / (SAT_A0 - SAT_A1);
    else t = (deg > SAT_A0 && deg <= 270) ? 0.0f : 1.0f;   // past either end
    const int sat = (int)lroundf(t * 100);
    if (sat == settings.accentSat) return;
    settings.accentSat = sat;
  } else {
    return;
  }
  applyAccent();
  refreshAccentPicker();
}

static void revertAccent() {
  settings.accentHue = prevHue;
  settings.accentSat = prevSat;
  pickMode = PICK_NONE;
  applyAccent();
}

static void onAccentDone(lv_event_t*) {
  settingsSave();
  backToMenu();
}

static void onAccentGesture(lv_event_t*) {
  if (pickMode != PICK_NONE || !swipedRight()) return;   // not while dragging a ring
  revertAccent();   // cancel: put the old colour back
  backToMenu();
}

static lv_obj_t* makeKnob(int size) {
  lv_obj_t* k = lv_obj_create(scrAccent);
  lv_obj_remove_style_all(k);
  lv_obj_set_size(k, size, size);
  lv_obj_set_style_radius(k, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(k, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(k, col(C_TEXT), 0);
  lv_obj_set_style_border_width(k, S(3), 0);
  lv_obj_set_style_outline_color(k, col(C_BG), 0);
  lv_obj_set_style_outline_width(k, S(2), 0);
  lv_obj_remove_flag(k, LV_OBJ_FLAG_CLICKABLE);
  return k;
}

static void buildAccent() {
  scrAccent = makeScreen();
  lv_obj_add_event_cb(scrAccent, onAccentGesture, LV_EVENT_GESTURE, nullptr);

  acWheel = lv_obj_create(scrAccent);
  lv_obj_remove_style_all(acWheel);
  lv_obj_set_size(acWheel, LCD_W, LCD_H);
  lv_obj_center(acWheel);
  lv_obj_remove_flag(acWheel, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(acWheel, onWheelDraw, LV_EVENT_DRAW_MAIN, nullptr);
  const lv_event_code_t codes[] = { LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED,
                                    LV_EVENT_PRESS_LOST, LV_EVENT_INDEV_RESET };
  for (lv_event_code_t c : codes) lv_obj_add_event_cb(acWheel, onWheelTouch, c, nullptr);

  lv_obj_t* t = makeLabel(scrAccent, FONT_S, "ACCENT", 0, -52);
  lv_obj_add_style(t, &stDim, 0);
  lv_obj_t* done = makeButton(scrAccent, 58, 58, LV_SYMBOL_OK, FONT_L, true, onAccentDone);
  lv_obj_align(done, LV_ALIGN_CENTER, 0, S(-6));
  acHex = makeLabel(scrAccent, FONT_S, "", 0, 36);
  lv_obj_add_style(acHex, &stDim, 0);

  acSatKnob = makeKnob(SAT_W + S(8));
  acHueKnob = makeKnob(HUE_W + S(6));
}

static void openAccent() {
  prevHue = settings.accentHue;
  prevSat = settings.accentSat;
  refreshAccentPicker();
  showScreen(scrAccent);
}

// ---------------------------------------------------------------------------
// Calibration walkthrough: empty, weight in the centre, then over each leg
// ---------------------------------------------------------------------------
enum CalStep { CAL_INTRO, CAL_EMPTY, CAL_CENTRE, CAL_LEG1, CAL_LEG2, CAL_LEG3, CAL_RESULT };
static lv_obj_t *calArc, *calStepLbl, *calText, *calNote, *calWeightBtn, *calWeightLbl, *calBtn, *calBtnLbl,
    *calRedo, *calDiagram, *calCentre;
static lv_obj_t* calDot[CELL_COUNT];
static int calStep = CAL_INTRO;
static bool calBusy = false;              // capturing a step
static const char* calMsg = nullptr;      // e.g. "It moved", shown until the next attempt
static cells::Result calRes;
static constexpr float LEG_DEG[CELL_COUNT] = { -90, 30, 150 };   // where the diagram draws legs A, B, C

static int calSlot(int step) {
  return step == CAL_EMPTY ? cells::SLOT_EMPTY : step == CAL_CENTRE ? cells::SLOT_CENTRE : cells::SLOT_LEG + (step - CAL_LEG1);
}

static void calShow() {
  char buf[96];
  const bool capStep = calStep >= CAL_EMPTY && calStep <= CAL_LEG3;
  if (capStep) snprintf(buf, sizeof buf, "STEP %d OF 5", calStep);
  else snprintf(buf, sizeof buf, "%s", calStep == CAL_RESULT ? (calRes.ok ? "DONE" : "NOT SAVED") : "CALIBRATE");
  setText(calStepLbl, buf);

  switch (calStep) {
    case CAL_INTRO:  snprintf(buf, sizeof buf, "You'll need a\nknown weight"); break;
    case CAL_EMPTY:  snprintf(buf, sizeof buf, "Clear the\nplatform"); break;
    case CAL_CENTRE: snprintf(buf, sizeof buf, "Put the %d g weight\nin the centre", settings.calWeightG); break;
    case CAL_LEG1:   snprintf(buf, sizeof buf, "Move it to the edge,\nover any leg"); break;
    case CAL_LEG2:   snprintf(buf, sizeof buf, "Now over a\ndifferent leg"); break;
    case CAL_LEG3:   snprintf(buf, sizeof buf, "And over the\nlast leg"); break;
    default:         snprintf(buf, sizeof buf, "%s", calRes.ok ? "Calibrated" : "Didn't work"); break;
  }
  setText(calText, buf);

  // Note: a problem, the result, or which cells were found
  if (calMsg) snprintf(buf, sizeof buf, "%s", calMsg);
  else if (calStep == CAL_RESULT && calRes.ok)
    snprintf(buf, sizeof buf, "All four placements within %.2f g", calRes.maxErrG);
  else if (calStep == CAL_RESULT) snprintf(buf, sizeof buf, "%s", calRes.problem ? calRes.problem : "");
  else buf[0] = 0;
  setText(calNote, buf);

  lv_obj_update_flag(calWeightBtn, LV_OBJ_FLAG_HIDDEN, calStep != CAL_INTRO);
  snprintf(buf, sizeof buf, "%d g  " LV_SYMBOL_EDIT, settings.calWeightG);
  setText(calWeightLbl, buf);

  const char* btn = calStep == CAL_INTRO ? "Start" : calBusy ? "Hold still" : calMsg ? "Try again"
                  : calStep == CAL_RESULT ? (calRes.ok ? "Save" : "Start over") : "Next";
  setText(calBtnLbl, btn);
  const bool allCells = cells::present() == 0x07;
  lv_obj_set_state(calBtn, LV_STATE_DISABLED, calBusy || (calStep == CAL_INTRO && !allCells));
  if (calStep == CAL_INTRO && !allCells) setText(calNote, "Not all three load cells found");
  lv_obj_update_flag(calRedo, LV_OBJ_FLAG_HIDDEN, !(calStep == CAL_RESULT && calRes.ok));
  lv_obj_update_flag(calDiagram, LV_OBJ_FLAG_HIDDEN, calStep == CAL_RESULT);
  if (!calBusy) lv_arc_set_value(calArc, 0);
}

static void refreshCal() {
  if (calBusy) {
    lv_arc_set_value(calArc, (int)(cells::captureProgress() * 1000));
    const cells::Capture st = cells::captureState();
    if (st == cells::CAP_MOVED) {
      calBusy = false;
      calMsg = "It moved: keep it still";
      calShow();
    } else if (st == cells::CAP_DONE) {
      calBusy = false;
      if (calStep >= CAL_LEG1) {   // each leg step must be over a new leg
        const int d = cells::dominantCell(calSlot(calStep));
        bool repeat = d < 0;
        for (int s = CAL_LEG1; s < calStep; s++)
          if (cells::dominantCell(calSlot(s)) == d) repeat = true;
        if (repeat) {
          calMsg = d < 0 ? "Move it nearer the edge" : "That's the same leg as before";
          calShow();
          return;
        }
      }
      calStep++;
      if (calStep > CAL_LEG3) {
        calRes = cells::solve((float)settings.calWeightG);
        calStep = CAL_RESULT;
      }
      calShow();
    }
  }

  // Diagram: the leg carrying the most weight right now lights up; captured legs are white
  const int live = (calStep >= CAL_LEG1 && calStep <= CAL_LEG3) ? cells::liveDominant() : -1;
  for (int i = 0; i < CELL_COUNT; i++) {
    bool done = false;
    for (int s = CAL_LEG1; s < calStep && s <= CAL_LEG3; s++)
      if (cells::dominantCell(calSlot(s)) == i) done = true;
    lv_obj_set_style_bg_color(calDot[i], col(i == live ? accentRgb() : done ? C_TEXT : C_TRACK), 0);
  }
  lv_obj_set_style_bg_color(calCentre, col(calStep == CAL_CENTRE ? accentRgb() : C_TRACK), 0);
}

static void onCalButton(lv_event_t*) {
  if (calBusy) return;
  if (calStep == CAL_INTRO || (calStep == CAL_RESULT && !calRes.ok)) {
    calStep = CAL_EMPTY;
    calMsg = nullptr;
  } else if (calStep == CAL_RESULT) {
    cells::apply(calRes);
    scale::clearTare();          // the new zero is the empty platform
    backToMenu();
    return;
  } else {
    cells::captureStart(calSlot(calStep));
    calBusy = true;
    calMsg = nullptr;
  }
  calShow();
}

static void onCalRedo(lv_event_t*) {
  calStep = CAL_EMPTY;
  calMsg = nullptr;
  calShow();
}

static void onCalWeight(lv_event_t*) { openEditor(F_CALWEIGHT, scrCal); }

static void onCalGesture(lv_event_t*) {
  if (swipedRight()) {           // cancel: nothing is saved
    calBusy = false;
    backToMenu();
  }
}

static lv_obj_t* makeDot(lv_obj_t* parent, int size, int x, int y) {
  lv_obj_t* d = lv_obj_create(parent);
  lv_obj_remove_style_all(d);
  lv_obj_set_size(d, S(size), S(size));
  lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(d, col(C_TRACK), 0);
  lv_obj_align(d, LV_ALIGN_CENTER, S(x), S(y));
  lv_obj_remove_flag(d, LV_OBJ_FLAG_CLICKABLE);
  return d;
}

static void buildCal() {
  scrCal = makeScreen();
  lv_obj_add_event_cb(scrCal, onCalGesture, LV_EVENT_GESTURE, nullptr);
  calArc = makeRing(scrCal);                  // fills as a step is captured
  lv_arc_set_range(calArc, 0, 1000);
  lv_obj_set_style_opa(calArc, LV_OPA_TRANSP, LV_PART_KNOB);

  calStepLbl = makeLabel(scrCal, FONT_S, "", 0, -80);
  lv_obj_add_style(calStepLbl, &stDim, 0);

  // Platform diagram: outline, centre and three legs
  calDiagram = lv_obj_create(scrCal);
  lv_obj_remove_style_all(calDiagram);
  lv_obj_set_size(calDiagram, S(100), S(84));
  lv_obj_align(calDiagram, LV_ALIGN_CENTER, 0, S(-29));
  lv_obj_remove_flag(calDiagram, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(calDiagram, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* plat = lv_obj_create(calDiagram);
  lv_obj_remove_style_all(plat);
  lv_obj_set_size(plat, S(48), S(48));
  lv_obj_set_style_radius(plat, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(plat, S(2), 0);
  lv_obj_set_style_border_color(plat, col(C_LINE), 0);
  lv_obj_center(plat);
  lv_obj_remove_flag(plat, LV_OBJ_FLAG_CLICKABLE);
  calCentre = makeDot(calDiagram, 8, 0, 0);
  for (int i = 0; i < CELL_COUNT; i++) {
    const float a = LEG_DEG[i] * (float)PI / 180.0f;
    calDot[i] = makeDot(calDiagram, 11, (int)lroundf(24 * cosf(a)), (int)lroundf(24 * sinf(a)));
    lv_obj_t* l = makeLabel(calDiagram, FONT_S, "A", (int)lroundf(38 * cosf(a)), (int)lroundf(36 * sinf(a)));
    char t[2] = { (char)('A' + i), 0 };
    lv_label_set_text(l, t);
    lv_obj_add_style(l, &stDim, 0);
  }

  calText = makeLabel(scrCal, FONT_M, "", 0, 12);
  lv_obj_set_style_text_align(calText, LV_TEXT_ALIGN_CENTER, 0);
  calNote = makeLabel(scrCal, FONT_S, "", 0, 44);
  lv_obj_add_style(calNote, &stAccentText, 0);
  lv_obj_set_width(calNote, S(176));
  lv_label_set_long_mode(calNote, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(calNote, LV_TEXT_ALIGN_CENTER, 0);

  calWeightBtn = makeButton(scrCal, 96, 30, "", FONT_S, false, onCalWeight);
  lv_obj_align(calWeightBtn, LV_ALIGN_CENTER, 0, S(46));
  calWeightLbl = lv_obj_get_child(calWeightBtn, 0);

  calBtn = makeButton(scrCal, 110, 36, "", FONT_M, true, onCalButton);
  lv_obj_add_style(calBtn, &stBtnOn, LV_STATE_DISABLED);
  lv_obj_set_style_opa(calBtn, LV_OPA_50, LV_STATE_DISABLED);
  lv_obj_align(calBtn, LV_ALIGN_CENTER, 0, S(80));
  calBtnLbl = lv_obj_get_child(calBtn, 0);

  calRedo = makeButton(scrCal, 70, 30, LV_SYMBOL_REFRESH "  Redo", FONT_S, false, onCalRedo);
  lv_obj_align(calRedo, LV_ALIGN_CENTER, 0, S(-29));   // where the diagram was
}

static void openCal() {
  calStep = CAL_INTRO;
  calBusy = false;
  calMsg = nullptr;
  calShow();
  showScreen(scrCal);
}

// ---------------------------------------------------------------------------
// Reset confirmation
// ---------------------------------------------------------------------------
static void onConfirmReset(lv_event_t*) {
  settingsReset();
  scale::setResolution(settings.decimals);
  applyAccent();
  displaySetBrightness(settings.brightness);
  backToMenu();
}

static void onConfirmCancel(lv_event_t*) { backToMenu(); }

static void onSwipeBackToMenu(lv_event_t*) {
  if (swipedRight()) backToMenu();
}

static void buildConfirm() {
  scrConfirm = makeScreen();
  lv_obj_add_event_cb(scrConfirm, onSwipeBackToMenu, LV_EVENT_GESTURE, nullptr);
  lv_obj_t* l = makeLabel(scrConfirm, FONT_M, "Reset all settings\nto defaults?", 0, -40);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_t* cancel = makeButton(scrConfirm, 140, 40, "Cancel", FONT_M, false, onConfirmCancel);
  lv_obj_align(cancel, LV_ALIGN_CENTER, 0, S(14));
  lv_obj_t* reset = makeButton(scrConfirm, 140, 40, "Reset", FONT_M, true, onConfirmReset);
  lv_obj_align(reset, LV_ALIGN_CENTER, 0, S(62));
}

static void openConfirm() { showScreen(scrConfirm); }

// ---------------------------------------------------------------------------
// Periodic refresh
// ---------------------------------------------------------------------------
static void uiTick(lv_timer_t*) {
  if (curScr == scrHome) refreshHome();
  else if (curScr == scrPhone) refreshPhone();
  else if (curScr == scrCal) refreshCal();
  else if (curPage >= 0) refreshMenuValues();   // battery level on the System page
}

bool uiBusy() { return tState == T_RUNNING; }

void uiWoke() {
  abandonTouch();   // the touch that woke us shouldn't also press something
  guardInput(GUARD_SCREEN_MS);
  if (curScr == scrPhone) {   // Bluetooth went off for the sleep
    phonelink::stop();
    goHome();
  }
  refreshHome();
}

void uiBegin() {
  for (int i = 0; i < WEIGHT_FONTS; i++)
    fontWeight[i] = lv_tiny_ttf_create_data(font_montserrat_ttf, font_montserrat_ttf_len, S(WEIGHT_SIZES[i]));
  scale::setResolution(settings.decimals);
  fontValue = lv_tiny_ttf_create_data(font_montserrat_ttf, font_montserrat_ttf_len, S(48));

  initStyles();
  applyAccent();
  buildHome();
  buildSettings();
  buildModes();
  buildPhone();
  buildEditor();
  buildAccent();
  buildConfirm();
  buildCal();

  curScr = scrHome;
  lv_screen_load(scrHome);
  refreshHome();
  lv_timer_create(uiTick, 50, nullptr);
  for (lv_indev_t* i = lv_indev_get_next(nullptr); i; i = lv_indev_get_next(i))
    lv_indev_add_event_cb(i, onIndevPressed, LV_EVENT_PRESSED, nullptr);
}
