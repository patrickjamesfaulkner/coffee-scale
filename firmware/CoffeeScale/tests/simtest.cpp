// Automated touch tests for the scale UI. Build and run with: make -C tests
// Each test runs in a forked child with a fresh LVGL/UI/scale state, fake time,
// simulated load cell readings and a fake battery.
//   simtest            run all tests (plus MONKEY_SEEDS random runs of MONKEY_ACTIONS each)
//   simtest <name>     run one test
#include <lvgl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>
#include "brew.h"
#include "cells.h"
#include "config.h"
#include "display.h"
#include "hx711.h"
#include "phonelink.h"
#include "platform.h"
#include "power.h"
#include "recipes.h"
#include "scale.h"
#include "settings.h"
#include "ui.h"
#include "weigh.h"

// ---------------------------------------------------------------------------
// Stubs for the hardware layers
// ---------------------------------------------------------------------------
static uint32_t fakeMs = 0;
uint32_t millis() { return fakeMs; }
static int lastBrightness = -1;
void displaySetBrightness(int pct) { lastBrightness = pct; }
void displaySleep(bool) {}
void displayBegin() {}
namespace power {
bool begin() { return true; }
void update() {}
int batteryPct() { return 70; }
bool charging() { return false; }
bool usbPower() { return true; }
bool takeKeyPress() { return false; }
}  // namespace power

// Stand-in for the Bluetooth link: tests set what it reports
static bool linkOn = false;
static phonelink::State linkState = phonelink::OFF;
static std::string linkReply;
namespace phonelink {
void start() { linkOn = true; linkState = WAITING; }
void stop() { linkOn = false; linkState = OFF; }
void poll() {}
State state() { return linkState; }
uint32_t lastActivityMs() { return 0; }
const char* lastReply() { return linkReply.c_str(); }
}  // namespace phonelink

static constexpr int W = LCD_W, H = LCD_H, CX = W / 2, CY = H / 2;
static uint32_t drawBuf[W * 40 / 2];
static void flushCb(lv_display_t* d, const lv_area_t*, uint8_t*) { lv_display_flush_ready(d); }
static int tx = 0, ty = 0;
static bool tdown = false;
static void touchCb(lv_indev_t*, lv_indev_data_t* d) {
  d->point.x = tx;
  d->point.y = ty;
  d->state = tdown ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
static int fails = 0;
#define CHECK(c, ...)                                         \
  do {                                                        \
    if (!(c)) {                                               \
      fails++;                                                \
      printf("    FAIL line %d: ", __LINE__);                 \
      printf(__VA_ARGS__);                                    \
      printf("\n");                                           \
    }                                                         \
  } while (0)

// The simulated platform: loads[0] is what sits on it (server + dripper), loads[1] the water
static Platform plat;
static uint32_t nextSample = 0;
static std::function<void()> stepHook;

// Stand-in for the HX711 driver: readings from the simulated platform, 80 a second
namespace hx711 {
void begin() {}
bool read(LoadSample* s) {
  if ((int32_t)(fakeMs - nextSample) < 0) return false;
  *s = plat.sample(nextSample);
  nextSample += 12;
  return true;
}
uint8_t present() { return plat.present; }
void sleep() {}
void wake() {}
}  // namespace hx711

static void step(uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 5) {
    fakeMs += 5;
    pumpReadings();
    scale::update(fakeMs);
    lv_timer_handler();
    if (stepHook) stepHook();
  }
}
static Platform::Load& water() { return plat.loads[1]; }
static void press(int x, int y) { tx = x; ty = y; tdown = true; step(40); }
static void moveTo(int x, int y, int steps = 8, int msPer = 20) {
  const int x0 = tx, y0 = ty;
  for (int i = 1; i <= steps; i++) {
    tx = x0 + (x - x0) * i / steps;
    ty = y0 + (y - y0) * i / steps;
    step(msPer);
  }
}
static void release() { tdown = false; step(300); }
static void tap(int x, int y, int holdMs = 80) { tx = x; ty = y; tdown = true; step(holdMs); release(); }
static void drag(int x1, int y1, int x2, int y2, int steps = 12, int msPer = 20) {
  press(x1, y1);
  moveTo(x2, y2, steps, msPer);
  step(40);
  release();
  step(600);
}
// Starts in the middle, clear of the rings. Waits first: a swipe within 0.3 s of a
// screen change is deliberately ignored by the double-tap guard.
static void swipeBack() { step(200); drag(CX - 80, CY + 10, CX + 200, CY + 10); }
static void pour(float grams, float seconds) {
  const float start = water().grams;
  const int n = (int)(seconds * 200);
  for (int i = 1; i <= n; i++) { water().grams = start + grams * i / n; step(5); }
}
// Coffee: a third load on the platform, added over `seconds` (0 = all at once)
static void addCoffee(float grams, float seconds) {
  if (plat.loads.size() < 3) plat.loads.push_back({ 0, 0.1f, -0.1f });
  const float start = plat.loads[2].grams;
  const int n = std::max(1, (int)(seconds * 200));
  for (int i = 1; i <= n; i++) { plat.loads[2].grams = start + grams * i / n; step(5); }
}
// Calibrate through the cells API (not the screens), as if done at the factory
static void calibrateDirect() {
  auto saved = plat.loads;
  auto cap = [](int slot) {
    cells::captureStart(slot);
    for (int i = 0; i < 1000 && cells::captureState() != cells::CAP_DONE; i++) step(10);
  };
  plat.loads.clear();
  step(300);
  cap(cells::SLOT_EMPTY);
  plat.loads = { { 100, 0, 0 } };
  step(300);
  cap(cells::SLOT_CENTRE);
  for (int i = 0; i < 3; i++) {
    float x, y;
    plat.overLeg(i, &x, &y);
    plat.loads = { { 100, x, y } };
    step(300);
    cap(cells::SLOT_LEG + i);
  }
  cells::apply(cells::solve(100));
  plat.loads = saved;
  step(300);
}

struct Lbl { std::string text; int cx, cy; };
static void collect(lv_obj_t* o, std::vector<Lbl>& out) {
  if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
  if (lv_obj_check_type(o, &lv_label_class)) {
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    out.push_back({ lv_label_get_text(o), (a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2 });
  }
  for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) collect(lv_obj_get_child(o, i), out);
}
static std::vector<Lbl> labels() {
  std::vector<Lbl> v;
  lv_obj_update_layout(lv_screen_active());
  collect(lv_screen_active(), v);
  return v;
}
static bool has(const char* t) {
  for (auto& l : labels()) if (l.text == t) return true;
  return false;
}
static bool findText(const char* t, Lbl* out) {
  for (auto& l : labels()) if (l.text == t) { *out = l; return true; }
  return false;
}
static std::string screen() {
  if (has(LV_SYMBOL_SETTINGS)) return "home";
  for (auto& l : labels())
    if (l.text.rfind("STEP ", 0) == 0 || l.text == "CALIBRATE" || l.text == "DONE" || l.text == "NOT SAVED") return "cal";
  if (has("ACCENT")) return "accent";
  if (has("MODE")) return "modes";
  if (has("PHONE")) return "phone";
  if (has(LV_SYMBOL_MINUS)) return "editor";
  if (has("Reset all settings\nto defaults?")) return "confirm";
  if (has("SETTINGS")) return "settings";
  if (has(LV_SYMBOL_LEFT "  Back")) return "page";
  return "?";
}
static bool tapText(const char* t) {
  Lbl l;
  if (!findText(t, &l)) { printf("    (tapText: '%s' not on screen)\n", t); return false; }
  if (hypotf(l.cx - (float)CX, l.cy - (float)CY) > W / 2 - 18) { printf("    (tapText: '%s' is off the glass)\n", t); return false; }
  tap(l.cx, l.cy);
  return true;
}
static bool scrollTo(const char* t) {
  for (int i = 0; i < 25; i++) {
    Lbl l;
    if (!findText(t, &l)) return false;
    const int dy = l.cy - CY;
    if (abs(dy) <= 45) return true;
    const int d = dy > 0 ? -std::min(dy, 170) : std::min(-dy, 170);
    drag(W - 70, CY - d / 2, W - 70, CY + d / 2, 20, 30);
  }
  return false;
}
static const char* groupOf(const char* row) {
  static const char* map[][2] = {
    { "Auto timer", "Scale" }, { "Overtime", "Scale" }, { "Resolution", "Scale" }, { "Ratio", "Scale" },
    { "Accent", "Display" }, { "Brightness", "Display" }, { "Sleep after", "Display" },
    { "Battery", "System" }, { "Reset settings", "System" }, { "Calibrate", "Scale" }, { "Load cells", "System" },
  };
  for (auto& m : map) if (!strcmp(m[0], row)) return m[1];
  return nullptr;
}
static std::string upper(const char* t) { std::string r(t); for (auto& c : r) c = toupper((unsigned char)c); return r; }
static bool openSettings() { tapText(LV_SYMBOL_SETTINGS); return screen() == "settings"; }
static bool gotoGroupList() {
  for (int i = 0; i < 5; i++) {
    const std::string sc = screen();
    if (sc == "settings") return true;
    if (sc == "home") { if (!openSettings()) return false; continue; }
    swipeBack();
  }
  return screen() == "settings";
}
static bool openGroup(const char* g) {
  if (screen() == "page" && has(upper(g).c_str())) return true;
  if (!gotoGroupList()) return false;
  return scrollTo(g) && tapText(g) && screen() == "page";
}
static bool showRow(const char* row) {
  const char* g = groupOf(row);
  if (!g || !openGroup(g)) { printf("    (can't reach the page for '%s')\n", row); return false; }
  return scrollTo(row);
}
static bool openRow(const char* row) { return showRow(row) && tapText(row); }
static void goHome() { for (int i = 0; i < 5 && screen() != "home"; i++) swipeBack(); }
static bool tapTimerButton() {
  for (const char* s : { LV_SYMBOL_PLAY, LV_SYMBOL_PAUSE, LV_SYMBOL_REFRESH })
    if (has(s)) return tapText(s);
  return false;
}
static std::string timerText() {   // the brew time, under the caption
  Lbl best;
  int bestD = 1 << 30;
  for (auto& l : labels())
    if (l.text.find(':') != std::string::npos && l.text.size() <= 5 && abs(l.cy - (CY + (40 * W / 240))) < bestD) {
      best = l;
      bestD = abs(l.cy - (CY + (40 * W / 240)));
    }
  return bestD < (12 * W / 240) ? best.text : "";
}
static void pt(float r, float deg, int* x, int* y) {
  *x = CX + (int)lroundf(r * cosf(deg * (float)M_PI / 180));
  *y = CY + (int)lroundf(r * sinf(deg * (float)M_PI / 180));
}
static int S(int v) { return v * W / 240; }
static bool waitFor(const char* text, int ms = 8000) {
  for (int t = 0; t < ms; t += 100) {
    if (has(text)) return true;
    step(100);
  }
  return has(text);
}
static std::string weightText() {   // the big readout, a little above the middle
  Lbl best;
  int bestD = 1 << 30;
  for (auto& l : labels())
    if (!l.text.empty() && (isdigit((unsigned char)l.text[0]) || l.text[0] == '-') && abs(l.cy - (CY - S(20))) < bestD) {
      best = l;
      bestD = abs(l.cy - (CY - S(20)));
    }
  return best.text;
}
// Coffee counts once it has settled: the pour's flow reading dies away, then 1.5 s still
static constexpr int SETTLE_WAIT = 3500;
static std::string pillText() {
  for (const char* s : { "SCALE", "ADD COFFEE", "UNCALIBRATED", "NO LOAD CELLS", "OVERLOAD" })
    for (auto& l : labels()) if (l.text == s) return s;
  for (auto& l : labels()) if (l.text.rfind("DOSE ", 0) == 0) return l.text;
  return "";
}
// The text under the weight: an instruction, GRAMS, or the flow rate
static std::string captionText() {
  lv_obj_update_layout(lv_screen_active());
  std::string best;
  int bestD = 1 << 30;
  for (auto& l : labels())
    if (abs(l.cy - (CY + S(14))) < bestD && abs(l.cx - CX) < S(40) && l.cy > CY - S(5) && l.cy < CY + S(28)) {
      best = l.text;
      bestD = abs(l.cy - (CY + S(14)));
    }
  return best;
}
static std::string pillNow() {   // whatever the pill says
  Lbl best;
  int bestD = 1 << 30;
  for (auto& l : labels())
    if (abs(l.cy - (CY - S(60))) < bestD) { best = l; bestD = abs(l.cy - (CY - S(60))); }
  return best.text;
}
static std::string topText() {
  Lbl best;
  int bestD = 1 << 30;
  for (auto& l : labels())
    if (abs(l.cy - (CY - S(84))) < bestD) { best = l; bestD = abs(l.cy - (CY - S(84))); }
  return best.text;
}
static std::string overText() {  // "+8" beside the timer, past a recipe's end
  for (auto& l : labels())
    if (l.text.size() > 1 && l.text[0] == '+' && l.text.find(' ') == std::string::npos) return l.text;
  return "";
}
static bool tapPill() {
  const std::string p = pillNow();
  return !p.empty() && tapText(p.c_str()) && screen() == "modes";
}
static const char* V60 = "V60 \xE2\x80\xA2 90\xC2\xB0" "C";
static const char* OREA = "Orea \xE2\x80\xA2 90\xC2\xB0" "C";
static float pillDose() {
  const std::string p = pillText();
  return p.rfind("DOSE ", 0) == 0 ? strtof(p.c_str() + 5, nullptr) : -1;
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------
struct Test { const char* name; std::function<void()> fn; };
static std::vector<Test> tests = {

  { "zeroes_at_power_on_and_tare", [] {
      step(1500);
      CHECK(weightText() == "0.0", "didn't zero at power-on (reads %s)", weightText().c_str());
      plat.loads.push_back({ 50, 0.2f, -0.1f });
      step(1500);
      CHECK(weightText() == "50.0", "50 g reads %s", weightText().c_str());
      tapText("TARE");
      step(500);
      CHECK(weightText() == "0.0", "after tare reads %s", weightText().c_str());
  } },

  { "placing_a_cup_doesnt_start_the_timer", [] {
      step(1500);
      plat.loads.push_back({ 250, 0, 0 });   // set a cup down in one go
      step(2000);
      CHECK(!uiBusy(), "setting a cup down started the auto timer");
      CHECK(weightText() == "250.0", "cup reads %s", weightText().c_str());
  } },

  { "timer_start_stop_reset", [] {
      step(300);
      tapTimerButton();                       // start
      step(5000);
      CHECK(timerText() == "0:05", "timer shows %s after 5 s", timerText().c_str());
      tapTimerButton();                       // stop
      step(3000);
      CHECK(timerText() == "0:05", "stopped timer kept running (%s)", timerText().c_str());
      CHECK(has(LV_SYMBOL_REFRESH), "stopped timer should offer reset");
      tapTimerButton();                       // reset
      CHECK(timerText() == "0:00" && has(LV_SYMBOL_PLAY), "reset failed (%s)", timerText().c_str());
  } },

  { "auto_timer_starts_on_pour", [] {
      step(300);
      tapText("TARE");
      step(2000);
      CHECK(timerText() == "0:00", "timer started without a pour");
      pour(45, 10);
      CHECK(uiBusy(), "pour didn't start the timer");
      CHECK(timerText() >= "0:08", "timer only at %s after a 10 s pour", timerText().c_str());
  } },

  { "auto_timer_off_stays_off", [] {
      settings.autoTimer = 0;
      step(300);
      tapText("TARE");
      pour(45, 10);
      CHECK(!uiBusy(), "timer started with Auto timer off");
  } },

  { "flow_rate_shows_while_pouring", [] {
      step(300);
      tapText("TARE");
      pour(30, 3);                            // 10 g/s
      Lbl l;
      bool shown = false;
      for (auto& x : labels()) if (x.text.find("g/s") != std::string::npos) { shown = true; l = x; }
      CHECK(shown, "no flow rate while pouring");
      CHECK(!has("GRAMS"), "GRAMS caption should give way to the flow rate");
      step(2000);
      CHECK(has("GRAMS"), "GRAMS caption didn't come back after pouring");
  } },

  { "slide_off_tare_cancels", [] {
      step(1500);
      plat.loads.push_back({ 50, 0, 0 });
      step(1500);
      Lbl l;
      findText("TARE", &l);
      press(l.cx, l.cy);
      moveTo(CX, CY - 40, 8);
      release();
      CHECK(fabsf(scale::grams() - 50) < 0.2f, "tare fired after sliding off (%.1f)", scale::grams());
  } },

  { "blank_taps_do_nothing", [] {
      step(300);
      const float g0 = scale::grams();
      for (int y = CY - S(40); y <= CY + S(60); y += 25)
        for (int x = CX - S(80); x <= CX + S(80); x += 25) {
          if (hypotf(x - (float)CX, y - (float)CY) > S(80)) continue;
          if (abs(y - (CY - S(60))) < S(18) && abs(x - CX) < S(70)) continue;   // the mode pill
          if (hypotf(x - (float)CX, y - (float)(CY + S(86))) < S(31) + 6) continue;   // the big start button
          tap(x, y);
          if (screen() != "home" || uiBusy() || fabsf(scale::grams() - g0) > 0.5f) {
            CHECK(false, "tap at (%d,%d) did something (screen %s, busy %d, %.1f g)", x, y, screen().c_str(), uiBusy(),
                  scale::grams());
            return;
          }
        }
  } },

  { "settings_navigation", [] {
      step(300);
      CHECK(openSettings(), "gear didn't open settings");
      CHECK(openGroup("Scale") && has("SCALE"), "Scale page didn't open");
      swipeBack();
      CHECK(screen() == "settings", "swipe from a page didn't go to the group list (%s)", screen().c_str());
      CHECK(openGroup("System"), "System page didn't open");
      tapText(LV_SYMBOL_LEFT "  Back");
      CHECK(screen() == "settings", "Back didn't go to the group list");
      swipeBack();
      CHECK(screen() == "home", "swipe from the group list didn't go home (%s)", screen().c_str());
  } },

  { "auto_timer_choices", [] {
      step(300);
      CHECK(openRow("Auto timer"), "no Auto timer row");
      CHECK(settings.autoTimer == AUTO_AFTER_COFFEE && has("After coffee"), "On pour -> After coffee failed (%d)",
            settings.autoTimer);
      tapText("Auto timer");
      CHECK(settings.autoTimer == AUTO_OFF && has("Off"), "After coffee -> Off failed (%d)", settings.autoTimer);
      tapText("Auto timer");
      CHECK(settings.autoTimer == AUTO_ON_POUR && has("On pour"), "Off -> On pour failed (%d)", settings.autoTimer);
      Lbl name, value;
      findText("Auto timer", &name);
      findText("On pour", &value);
      CHECK(value.cy > name.cy + 10, "the option should sit under the name (name y %d, option y %d)", name.cy, value.cy);
  } },

  { "resolution_choices", [] {
      step(1500);
      plat.loads.push_back({ 50, 0.2f, -0.1f });
      step(1500);
      CHECK(weightText() == "50.0", "50 g reads %s", weightText().c_str());
      CHECK(openRow("Resolution"), "no Resolution row");
      CHECK(settings.decimals == 2 && has("0.01 g"), "0.1 g -> 0.01 g failed (%d)", settings.decimals);
      goHome();
      step(1500);
      CHECK(weightText() == "50.00", "50 g at 0.01 g reads %s", weightText().c_str());
      openRow("Resolution");
      CHECK(settings.decimals == 0 && has("1 g"), "0.01 g -> 1 g failed (%d)", settings.decimals);
      goHome();
      step(1500);
      CHECK(weightText() == "50", "50 g at 1 g reads %s", weightText().c_str());
      plat.loads.clear();
      step(1500);
      CHECK(weightText() == "-300", "taking everything off reads %s", weightText().c_str());
  } },

  { "long_weights_fit_inside_the_ring", [] {
      settings.decimals = 2;
      scale::setResolution(2);
      step(1500);
      const float ringIn = S(232) / 2.0f - S(8) - S(12);   // inner edge of the ring
      for (float g : { 8.88f, 88.88f, 888.88f, 2888.88f }) {
        plat.loads = { { 300, 0, 0 }, { g, 0, 0 } };
        step(2500);
        Lbl l;
        lv_obj_t* scr = lv_screen_active();
        lv_obj_update_layout(scr);
        const std::string txt = weightText();
        lv_obj_t* lbl = nullptr;
        std::function<void(lv_obj_t*)> find = [&](lv_obj_t* o) {
          if (lv_obj_check_type(o, &lv_label_class) && txt == lv_label_get_text(o)) lbl = o;
          for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) find(lv_obj_get_child(o, i));
        };
        find(scr);
        if (!lbl) { CHECK(false, "%.2f g: readout not found", g); continue; }
        lv_area_t a;
        lv_obj_get_coords(lbl, &a);
        // digits fill about the middle 70% of the label's height
        const int h = a.y2 - a.y1, top = a.y1 + h * 15 / 100, bot = a.y2 - h * 15 / 100;
        float worst = 0;
        for (int x : { (int)a.x1, (int)a.x2 })
          for (int y : { top, bot }) worst = std::max(worst, hypotf(x - (float)CX, y - (float)CY));
        CHECK(worst <= ringIn - 4, "%s: corner %.0f px from the centre, ring starts at %.0f", txt.c_str(), worst, ringIn);
        CHECK(lv_obj_get_style_text_font(lbl, 0)->line_height >= S(39) * 9 / 10, "%s: font shrank too far", txt.c_str());
      }
  } },

  { "after_coffee_waits_for_the_water", [] {
      settings.autoTimer = AUTO_AFTER_COFFEE;
      step(1500);
      CHECK(pillText() == "ADD COFFEE", "pill shows '%s' before the coffee", pillText().c_str());
      addCoffee(15, 1.5f);                     // tipped in from a dosing cup
      step(SETTLE_WAIT);
      CHECK(!uiBusy(), "adding the coffee started the timer");
      CHECK(fabsf(pillDose() - 15) <= 0.2f, "pill shows '%s', expected the 15 g dose", pillText().c_str());
      pour(45, 10);
      CHECK(uiBusy(), "pouring water didn't start the timer");
      CHECK(timerText() == "0:09" || timerText() == "0:10", "timer at %s after a 10 s pour (should count from its start)",
            timerText().c_str());
      CHECK(fabsf(pillDose() - 15) <= 0.2f, "dose should stay on show while brewing ('%s')", pillText().c_str());
      tapTimerButton();                        // stop
      tapTimerButton();                        // reset
      step(500);
      CHECK(pillText() == "ADD COFFEE", "resetting the timer should start over ('%s')", pillText().c_str());
  } },

  { "after_coffee_ground_straight_in", [] {
      settings.autoTimer = AUTO_AFTER_COFFEE;
      step(1500);
      addCoffee(18, 15);                       // 1.2 g/s from the grinder
      CHECK(!uiBusy(), "grinding into the dripper started the timer");
      step(SETTLE_WAIT);
      CHECK(fabsf(pillDose() - 18) <= 0.2f, "pill shows '%s', expected 18 g", pillText().c_str());
      pour(50, 10);
      CHECK(uiBusy(), "pour didn't start the timer");
  } },

  { "after_coffee_in_spoonfuls", [] {
      settings.autoTimer = AUTO_AFTER_COFFEE;
      step(1500);
      // 6 g, then 8 g (that's enough to count), then the ones most like a short pour
      const float spoons[][2] = { { 6, 0.4f }, { 8, 0.3f }, { 12, 0.8f }, { 8, 1.0f } };
      for (auto& s : spoons) {
        addCoffee(s[0], s[1]);
        step(SETTLE_WAIT);
        CHECK(!uiBusy(), "a %.0f g spoonful over %.1f s started the timer", s[0], s[1]);
      }
      CHECK(fabsf(pillDose() - 34) <= 0.4f, "pill shows '%s', expected 34 g", pillText().c_str());
      pour(45, 10);
      CHECK(uiBusy(), "pour didn't start the timer");
  } },

  { "after_coffee_ignores_dripper_and_filter", [] {
      settings.autoTimer = AUTO_AFTER_COFFEE;
      step(1500);
      plat.loads.push_back({ 120, 0, 0.1f });   // another dripper put down
      step(SETTLE_WAIT);
      CHECK(pillText() == "ADD COFFEE", "a 120 g dripper counted as coffee ('%s')", pillText().c_str());
      plat.loads.push_back({ 2, 0, 0 });        // paper filter
      step(SETTLE_WAIT);
      CHECK(pillText() == "ADD COFFEE", "a paper filter counted as coffee ('%s')", pillText().c_str());
      addCoffee(16, 1);
      step(SETTLE_WAIT);
      CHECK(fabsf(pillDose() - 16) <= 0.2f, "pill shows '%s', expected 16 g (not counting the filter)", pillText().c_str());
  } },

  { "after_coffee_tare_straight_after", [] {
      settings.autoTimer = AUTO_AFTER_COFFEE;
      step(1500);
      addCoffee(15, 0);                         // dumped in, tared at once, then the pour
      step(700);
      tapText("TARE");
      CHECK(fabsf(pillDose() - 15) <= 0.3f, "tare straight after the coffee lost it ('%s')", pillText().c_str());
      pour(45, 10);
      CHECK(uiBusy(), "pour didn't start the timer");
      step(1500);
      CHECK(fabsf(scale::grams() - 45) <= 0.3f, "after the tare it should show the water (%.1f)", scale::grams());
  } },

  { "after_coffee_gentle_pour", [] {
      settings.autoTimer = AUTO_AFTER_COFFEE;
      step(1500);
      addCoffee(15, 1);
      step(SETTLE_WAIT);
      pour(15, 10);                             // 1.5 g/s
      CHECK(uiBusy(), "a gentle 1.5 g/s pour didn't start the timer");
      CHECK(timerText() == "0:09" || timerText() == "0:10", "timer at %s after a 10 s pour", timerText().c_str());
  } },

  { "after_coffee_off_on_pour_unchanged", [] {
      settings.autoTimer = AUTO_ON_POUR;
      step(1500);
      CHECK(pillText() == "SCALE", "On pour mode shows '%s'", pillText().c_str());
      addCoffee(15, 2);
      CHECK(uiBusy(), "On pour should start on anything poured in, coffee included");
  } },

  { "ratio_editor_saves_and_cancels", [] {
      step(300);
      CHECK(openRow("Ratio"), "no Ratio row");
      CHECK(screen() == "editor" && has("1:16.7"), "ratio editor didn't open on 1:16.7");
      tapText(LV_SYMBOL_PLUS);
      tapText(LV_SYMBOL_PLUS);
      CHECK(has("1:16.9"), "+ didn't step by 0.1");
      tapText(LV_SYMBOL_OK);
      CHECK(settings.ratioX10 == 169 && screen() == "page", "Done didn't save (%d)", settings.ratioX10);
      tapText("Ratio");
      tapText(LV_SYMBOL_MINUS);
      swipeBack();
      CHECK(settings.ratioX10 == 169, "cancel saved the value (%d)", settings.ratioX10);
  } },

  { "editor_limits", [] {
      step(300);
      openRow("Ratio");
      Lbl l;
      findText(LV_SYMBOL_MINUS, &l);
      tap(l.cx, l.cy, 6000);
      CHECK(has("1:10.0"), "minimum isn't 1:10.0");
      findText(LV_SYMBOL_PLUS, &l);
      tap(l.cx, l.cy, 12000);
      CHECK(has("1:20.0"), "maximum isn't 1:20.0");
  } },

  { "sleep_zero_reads_never", [] {
      step(300);
      openRow("Sleep after");
      Lbl l;
      findText(LV_SYMBOL_MINUS, &l);
      tap(l.cx, l.cy, 4000);
      CHECK(has("Never"), "0 minutes should read 'Never'");
      tapText(LV_SYMBOL_OK);
      CHECK(settings.sleepMin == 0 && has("Never"), "Never not saved/shown on the row");
  } },

  { "brightness_preview_restored_on_cancel", [] {
      step(300);
      openRow("Brightness");
      tapText(LV_SYMBOL_MINUS);
      tapText(LV_SYMBOL_MINUS);
      CHECK(lastBrightness == 70, "no live preview (%d)", lastBrightness);
      swipeBack();
      CHECK(lastBrightness == settings.brightness, "preview %d not restored", lastBrightness);
  } },

  { "editor_ring_gap_can_not_jump", [] {
      step(300);
      openRow("Ratio");
      int x, y;
      pt(S(102), 210, &x, &y);
      press(x, y);                             // grab low on the ring
      for (float a = 210; a >= 145; a -= 5) { pt(S(102), a, &x, &y); tx = x; ty = y; step(20); }   // to the min end
      for (float a = 145; a >= 35; a -= 5) { pt(S(102), a, &x, &y); tx = x; ty = y; step(20); }    // across the gap
      release();
      CHECK(settings.ratioX10 == 167, "ratio saved without Done");
      CHECK(has("1:10.0"), "crossing the gap moved the value off the minimum");
  } },

  { "accent_pick_and_cancel", [] {
      step(300);
      CHECK(openRow("Accent") && screen() == "accent", "no accent picker");
      drag(CX, S(8), CX + S(60), S(22));      // along the top of the hue ring
      const int h1 = settings.accentHue;
      CHECK(h1 != 190, "dragging the hue ring didn't change the colour");
      tapText(LV_SYMBOL_OK);
      CHECK(screen() == "page", "Done didn't go back");
      openRow("Accent");
      drag(CX, S(8), CX - S(60), S(22));
      swipeBack();
      CHECK(settings.accentHue == h1, "cancel didn't restore the colour (%d vs %d)", settings.accentHue, h1);
  } },

  { "mode_picker", [] {
      step(300);
      CHECK(tapPill(), "tapping the pill didn't open the modes");
      CHECK(has("Scale") && has("Ratio") && has(V60) && has(OREA), "modes list incomplete");
      CHECK(has("250 g \xE2\x80\xA2 2:20 \xE2\x80\xA2 1:16.7"), "V60 row should say 250 g, 2:20, 1:16.7");
      swipeBack();
      CHECK(screen() == "home" && pillNow() == "SCALE", "swipe back from modes (%s, '%s')", screen().c_str(), pillNow().c_str());
      tapPill();
      scrollTo("Ratio");
      tapText("Ratio");
      CHECK(screen() == "home" && pillNow() == "RATIO 1:16.7" && settings.mode == MODE_RATIO, "picking Ratio: '%s'",
            pillNow().c_str());
      tapPill();
      scrollTo(OREA);
      tapText(OREA);
      CHECK(pillNow() == OREA && settings.mode == MODE_RECIPE && settings.recipeIdx == 1, "picking Orea: '%s'",
            pillNow().c_str());
      tapPill();
      CHECK(has(LV_SYMBOL_OK), "the current mode should be ticked");
      scrollTo(LV_SYMBOL_LEFT "  Back");
      tapText(LV_SYMBOL_LEFT "  Back");
      CHECK(screen() == "home" && settings.mode == MODE_RECIPE, "Back should leave the mode alone");
  } },

  { "ratio_mode_brew", [] {
      settings.mode = MODE_RATIO;
      step(1500);
      CHECK(captionText() == "ADD COFFEE", "caption '%s' before the coffee", captionText().c_str());
      addCoffee(18, 1.5f);
      step(SETTLE_WAIT);
      char want[24];
      snprintf(want, sizeof want, "TO %ld g", lroundf(brew::doseG() * 16.7f));
      CHECK(fabsf(brew::doseG() - 18) < 0.2f && captionText() == want, "dose %.1f, caption '%s' (want '%s')",
            brew::doseG(), captionText().c_str(), want);
      CHECK(weightText() == "0.0" && topText() == "18.0 g", "before pouring: weight %s, top '%s'", weightText().c_str(),
            topText().c_str());
      pour(100, 20);
      CHECK(uiBusy(), "the first pour didn't start the timer");
      step(1500);
      CHECK(fabsf(scale::grams() - 118) < 0.3f && fabsf(strtof(weightText().c_str(), nullptr) - 100) < 0.3f,
            "the big number should be the water (%s)", weightText().c_str());
      const int ring = lv_arc_get_value(lv_obj_get_child(lv_screen_active(), 0));
      CHECK(abs(ring - 333) < 10, "ring at %d, expected about a third", ring);
      pour(brew::doseG() * 16.7f - 100, 30);
      step(1500);
      CHECK(captionText() == "ON TARGET", "after pouring to the target: '%s'", captionText().c_str());
      pour(3, 1);
      step(1500);
      CHECK(captionText().find("OVER") != std::string::npos, "3 g more should be over: '%s'", captionText().c_str());
      tapTimerButton();
      CHECK(captionText() == "1:16.9", "stopped: '%s' (the ratio achieved)", captionText().c_str());
  } },

  { "recipe_mode_follows_the_v60", [] {
      settings.mode = MODE_RECIPE;
      settings.recipeIdx = 0;
      step(1500);
      CHECK(pillNow() == V60 && captionText() == "ADD COFFEE", "before: '%s' '%s'", pillNow().c_str(), captionText().c_str());
      addCoffee(15, 1);
      step(SETTLE_WAIT);
      CHECK(captionText() == "POUR TO 45 g", "ready: '%s'", captionText().c_str());
      pour(22.5f, 5);                          // the bloom, at 4.5 g/s
      CHECK(uiBusy() && pillNow() == "BLOOM", "half way through the bloom: busy %d, '%s'", uiBusy(), pillNow().c_str());
      CHECK(captionText() == "TO 45 g", "bloom caption '%s'", captionText().c_str());
      lv_obj_t* dot = lv_obj_get_child(lv_screen_active(), 1);
      CHECK(!lv_obj_has_flag(dot, LV_OBJ_FLAG_HIDDEN), "the pace marker should show during a pour");
      pour(22.5f, 5);
      step(20000);                             // into the bloom's wait
      CHECK(pillNow() == "WAIT" && captionText().rfind("NEXT 0:", 0) == 0, "wait: '%s' '%s'", pillNow().c_str(),
            captionText().c_str());
      CHECK(lv_obj_has_flag(dot, LV_OBJ_FLAG_HIDDEN), "no pace marker during a wait");
      while (timerText() < "0:55") step(200);
      step(300);
      CHECK(pillNow() == "POUR 2 OF 2" && captionText() == "TO 250 g", "second pour: '%s' '%s'", pillNow().c_str(),
            captionText().c_str());
      pour(205, 35);
      step(1500);
      CHECK(pillNow() == "DRAWDOWN" && captionText().rfind("ENDS 0:", 0) == 0, "drawdown: '%s' '%s'", pillNow().c_str(),
            captionText().c_str());
      for (int i = 0; i < 1000 && overText() != "+8"; i++) step(100);
      CHECK(pillNow() == "OVER" && captionText() == "1:16.7", "past the end: '%s' '%s'", pillNow().c_str(),
            captionText().c_str());
      CHECK(timerText() == "2:20" && overText() == "+8", "8 s over should show 2:20 +8, not '%s' '%s'",
            timerText().c_str(), overText().c_str());
      CHECK(uiBusy(), "the timer keeps going until you stop it (for the last drips)");
      tapTimerButton();
      CHECK(pillNow() == "DONE" && timerText() == "2:20" && overText().rfind("+", 0) == 0, "stopped: '%s' %s %s",
            pillNow().c_str(), timerText().c_str(), overText().c_str());
  } },

  { "recipe_scales_to_the_dose", [] {
      settings.mode = MODE_RECIPE;
      settings.recipeIdx = 0;
      step(1500);
      addCoffee(18, 1);
      step(SETTLE_WAIT);
      CHECK(captionText() == "POUR TO 54 g", "18 g of coffee on a 15 g recipe: '%s'", captionText().c_str());
  } },

  { "recipe_with_the_coffee_already_in", [] {
      settings.mode = MODE_RECIPE;
      settings.recipeIdx = 0;
      step(1500);                              // dripper with coffee in it, zeroed at power-on
      CHECK(captionText() == "ADD COFFEE", "'%s'", captionText().c_str());
      pour(45, 10);
      CHECK(uiBusy(), "a steady pour should count as the water when no coffee was weighed");
      CHECK(timerText() == "0:09" || timerText() == "0:10", "timer %s after a 10 s pour", timerText().c_str());
      step(500);
      CHECK(topText() == "15 g" && pillNow() == "WAIT", "as written for 15 g: top '%s', pill '%s'", topText().c_str(),
            pillNow().c_str());
  } },

  { "tare_mid_brew_keeps_counting", [] {
      settings.mode = MODE_RATIO;
      step(1500);
      addCoffee(15, 1);
      step(SETTLE_WAIT);
      pour(50, 10);
      step(1500);
      tapText("TARE");
      pour(50, 10);
      step(1500);
      CHECK(fabsf(strtof(weightText().c_str(), nullptr) - 100) < 0.4f, "water after a tare mid-brew: %s", weightText().c_str());
  } },

  { "overtime_styles", [] {
      char err[64];
      CHECK(recipesAdd("Quick, 20(5):{0:10}", err, sizeof err), "couldn't add a recipe: %s", err);
      settings.mode = MODE_RECIPE;
      settings.recipeIdx = 2;
      step(1500);
      addCoffee(15, 1);
      step(SETTLE_WAIT);
      pour(20, 5);
      for (int i = 0; i < 200 && overText() != "+3"; i++) step(100);   // the main time stops at the end
      CHECK(timerText() == "0:10" && overText() == "+3", "count up: '%s' '%s'", timerText().c_str(), overText().c_str());
      CHECK(openRow("Overtime") && settings.overtime == OVERTIME_TOTAL && has("2:28"), "setting didn't change (%d)",
            settings.overtime);
      goHome();
      CHECK(timerText() >= "0:15" && overText().empty(), "total time: '%s' '%s'", timerText().c_str(), overText().c_str());
      for (int i = 0; i < 70; i++) step(1000);   // over a minute over
      openRow("Overtime");
      goHome();
      CHECK(timerText() == "0:10" && overText().rfind("+1:", 0) == 0, "a minute over: '%s' '%s'", timerText().c_str(),
            overText().c_str());
  } },

  { "start_button_big_until_pressed", [] {
      auto obj = [](const char* text) -> lv_obj_t* {   // the button holding this label
        lv_obj_t* found = nullptr;
        std::function<void(lv_obj_t*)> walk = [&](lv_obj_t* o) {
          if (lv_obj_check_type(o, &lv_label_class) && !strcmp(lv_label_get_text(o), text)) found = lv_obj_get_parent(o);
          for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) walk(lv_obj_get_child(o, i));
        };
        walk(lv_screen_active());
        return found;
      };
      auto playSize = [&] {
        lv_obj_update_layout(lv_screen_active());
        for (const char* s : { LV_SYMBOL_PLAY, LV_SYMBOL_PAUSE, LV_SYMBOL_REFRESH })
          if (lv_obj_t* b = obj(s)) return (int)lv_obj_get_width(b);
        return -1;
      };
      // Nothing overlaps, everything is on the glass, and the button clears the time above it
      auto layoutOk = [&](const char* when) {
        lv_obj_update_layout(lv_screen_active());
        struct C { float x, y, r; };
        auto circle = [](lv_obj_t* o) {
          lv_area_t a;
          lv_obj_get_coords(o, &a);
          return C{ (a.x1 + a.x2) / 2.0f, (a.y1 + a.y2) / 2.0f, (a.x2 - a.x1 + 1) / 2.0f };
        };
        lv_obj_t* play = obj(LV_SYMBOL_PLAY);
        if (!play) play = obj(LV_SYMBOL_PAUSE);
        const C p = circle(play), t = circle(obj("TARE")), g = circle(obj(LV_SYMBOL_SETTINGS));
        for (const C& c : { p, t, g })
          CHECK(hypotf(c.x - CX, c.y - CY) + c.r <= W / 2.0f - 4, "%s: a button runs off the glass", when);
        CHECK(hypotf(p.x - t.x, p.y - t.y) >= p.r + t.r + 4 && hypotf(p.x - g.x, p.y - g.y) >= p.r + g.r + 4,
              "%s: buttons touch", when);
        Lbl time;
        for (auto& l : labels()) if (l.text == timerText()) time = l;
        CHECK(p.y - p.r > time.cy + 22, "%s: the button reaches the time (top %.0f, time centre %d)", when, p.y - p.r, time.cy);
      };
      step(500);
      CHECK(playSize() == S(62), "scale mode, waiting: start button %d px, expected %d", playSize(), S(62));
      layoutOk("big");
      tapTimerButton();
      step(300);
      CHECK(playSize() == S(50), "running: %d px, expected %d", playSize(), S(50));
      layoutOk("running");
      tapTimerButton();
      step(300);
      CHECK(playSize() == S(50), "stopped: %d px", playSize());
      tapTimerButton();                         // reset: waiting again
      step(300);
      CHECK(playSize() == S(62), "after reset: %d px", playSize());
      settings.mode = MODE_RATIO;
      step(300);
      CHECK(playSize() == S(62), "ratio mode: %d px", playSize());
      settings.mode = MODE_RECIPE;
      step(300);
      CHECK(playSize() == S(50), "recipe mode keeps the normal size: %d px", playSize());
      char err[64];
      while (recipesCount()) recipesDelete(0, err, sizeof err);
      step(300);
      CHECK(playSize() == S(62), "recipe mode with none saved: %d px", playSize());
      settings.mode = MODE_SCALE;
      step(300);
      pour(30, 5);                              // the auto timer starting it shrinks it too
      step(300);
      CHECK(uiBusy() && playSize() == S(50), "auto-started: busy %d, %d px", uiBusy(), playSize());
  } },

  { "phone_screen", [] {
      const char* row = "Add from phone";
      step(300);
      tapPill();
      CHECK(scrollTo(row) && has(LV_SYMBOL_BLUETOOTH " 2 of 12 saved"), "no 'Add from phone' row");
      CHECK(!linkOn, "Bluetooth should be off until the phone screen opens");
      tapText(row);
      CHECK(screen() == "phone" && linkOn, "phone screen: %s, Bluetooth %d", screen().c_str(), linkOn);
      CHECK(has("Waiting for phone") && has("2 of 12 recipes saved"), "waiting screen");
      linkState = phonelink::CONNECTED;
      char err[64];
      recipesAdd("Kalita, 92C, 20g, 60(10):[30]:260(40)", err, sizeof err);   // as if sent from the phone
      linkReply = "Added as recipe 3";
      step(200);
      CHECK(has("Phone connected") && has("Added as recipe 3"), "connected screen");
      linkReply = "Not added: Expected wait time at character 21";
      step(200);
      Lbl l;
      CHECK(findText(linkReply.c_str(), &l), "a long reply should show");
      tapText(LV_SYMBOL_OK);
      CHECK(screen() == "modes" && !linkOn, "done: %s, Bluetooth %d", screen().c_str(), linkOn);
      CHECK(scrollTo("Kalita \xE2\x80\xA2 92\xC2\xB0" "C"), "the new recipe should be in the list");
      scrollTo(row);
      tapText(row);
      CHECK(linkOn, "reopening");
      swipeBack();
      CHECK(screen() == "modes" && !linkOn, "swipe: %s, Bluetooth %d", screen().c_str(), linkOn);
      scrollTo(row);
      tapText(row);
      uiWoke();                                 // asleep and woken on the phone screen
      step(500);
      CHECK(screen() == "home" && !linkOn, "after sleep: %s, Bluetooth %d", screen().c_str(), linkOn);
  } },

  { "named_recipes_on_the_scale", [] {
      char err[64];
      CHECK(recipesAdd("\"Caf\xC3\xA9 Pe\xC3\xB1" "as\", V60, 90C, 45(10):[45]:205(35):{2:20}", err, sizeof err), "add: %s", err);
      CHECK(recipesAdd("\"Finca El Paraiso Lychee Anaerobic\", Kalita Wave, 92C, 20g, 60(10):[30]:260(40)", err, sizeof err),
            "add: %s", err);
      step(300);
      tapPill();
      CHECK(scrollTo("Cafe Penas"), "the name shows in the list, without accents");
      CHECK(has("V60 \xE2\x80\xA2 90\xC2\xB0" "C\n250 g \xE2\x80\xA2 2:20 \xE2\x80\xA2 1:16.7"), "brewer and temperature under the name");
      tapText("Cafe Penas");
      CHECK(screen() == "home" && pillNow() == "Cafe Penas", "pill: '%s'", pillNow().c_str());
      tapPill();
      // In the list a long name ends in "..." (LVGL shortens it in the label)
      std::string listed;
      for (int i = 0; i < 6 && listed.empty(); i++) {
        for (auto& l : labels()) if (l.text.rfind("Finca El", 0) == 0) listed = l.text;
        if (listed.empty()) drag(W - 70, CY + 120, W - 70, CY - 60, 20, 30);
      }
      CHECK(listed.size() > 3 && listed.compare(listed.size() - 3, 3, "...") == 0, "long name in the list: '%s'", listed.c_str());
      scrollTo(listed.c_str());
      tapText(listed.c_str());
      step(300);
      const std::string p = pillNow();
      CHECK(p.rfind("Finca", 0) == 0 && p.size() > 3 && p.compare(p.size() - 3, 3, "...") == 0, "long name shortened: '%s'", p.c_str());
      Lbl pl;
      findText(p.c_str(), &pl);
      CHECK(abs(pl.cx - CX) < 4, "the shortened name stays centred (%d)", pl.cx);
      // The label isn't rewritten every refresh (that would redraw it constantly)
      lv_obj_t* label = nullptr;
      std::function<void(lv_obj_t*)> walk = [&](lv_obj_t* o) {
        if (lv_obj_check_type(o, &lv_label_class) && p == lv_label_get_text(o)) label = o;
        for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) walk(lv_obj_get_child(o, i));
      };
      walk(lv_screen_active());
      const char* before = label ? lv_label_get_text(label) : nullptr;
      step(500);
      CHECK(label && lv_label_get_text(label) == before, "the pill's text was set again without changing");
  } },

  { "no_recipes_saved", [] {
      char err[64];
      while (recipesCount()) recipesDelete(0, err, sizeof err);
      settings.mode = MODE_RECIPE;
      step(300);
      CHECK(pillNow() == "NO RECIPES", "pill '%s'", pillNow().c_str());
      tapPill();
      scrollTo("Add from phone");
      CHECK(has(LV_SYMBOL_BLUETOOTH " 0 of 12 saved"), "the modes list should offer adding from a phone");
  } },

  { "reset_confirm", [] {
      step(300);
      openRow("Auto timer");                   // to After coffee
      openRow("Resolution");                   // to 0.01 g
      openRow("Reset settings");
      CHECK(screen() == "confirm", "no confirm screen");
      tapText("Cancel");
      CHECK(settings.autoTimer == AUTO_AFTER_COFFEE && settings.decimals == 2, "cancel reset the settings");
      openRow("Reset settings");
      tapText("Reset");
      CHECK(settings.autoTimer == AUTO_ON_POUR && settings.decimals == 1 && screen() == "page",
            "reset didn't restore defaults");
      goHome();
      step(1000);
      CHECK(weightText() == "0.0", "after reset the readout should be back to 0.1 g (%s)", weightText().c_str());
  } },

  { "double_tap_gear_lands_on_settings", [] {
      step(300);
      Lbl l;
      findText(LV_SYMBOL_SETTINGS, &l);
      for (int i = 0; i < 2; i++) { tx = l.cx; ty = l.cy; tdown = true; step(60); tdown = false; step(120); }
      step(400);
      CHECK(screen() == "settings", "double-tapping the gear ended on %s", screen().c_str());
  } },

  { "double_tap_back_lands_home", [] {
      step(300);
      openSettings();
      Lbl l;
      findText(LV_SYMBOL_LEFT "  Back", &l);
      for (int i = 0; i < 2; i++) { tx = l.cx; ty = l.cy; tdown = true; step(60); tdown = false; step(120); }
      step(400);
      CHECK(screen() == "home" && !uiBusy(), "double-tapping Back ended on %s (busy %d)", screen().c_str(), uiBusy());
  } },
};

// ---------------------------------------------------------------------------
// Load cells and calibration (these start uncalibrated or without cells)
// ---------------------------------------------------------------------------
static void calStep(const char* stepTitle, std::function<void()> place) {
  CHECK(waitFor(stepTitle), "never reached %s", stepTitle);
  place();
  step(400);
  tapText("Next");
}
static std::vector<Test> calTests = {
  { "uncalibrated_shows_in_the_pill", [] {
      step(1500);
      CHECK(has("UNCALIBRATED"), "no UNCALIBRATED status");
  } },

  { "no_load_cells_says_so", [] {
      step(1500);
      CHECK(has("NO LOAD CELLS") && has("---"), "missing cells not reported");
      CHECK(openRow("Calibrate") && screen() == "cal", "no calibration screen");
      CHECK(has("Not all three load cells found"), "walkthrough doesn't warn about missing cells");
      tapText("Start");
      CHECK(has("CALIBRATE"), "Start should be disabled without the cells");
  } },

  { "calibration_walkthrough", [] {
      step(1500);
      CHECK(openRow("Calibrate") && screen() == "cal", "no calibration screen");
      CHECK(has("100 g  " LV_SYMBOL_EDIT), "weight button missing");
      tapText("Start");
      calStep("STEP 1 OF 5", [] { plat.loads.clear(); });
      calStep("STEP 2 OF 5", [] { plat.loads = { { 100, 0, 0 } }; });
      calStep("STEP 3 OF 5", [] { float x, y; plat.overLeg(1, &x, &y); plat.loads = { { 100, x, y } }; });
      calStep("STEP 4 OF 5", [] { float x, y; plat.overLeg(2, &x, &y); plat.loads = { { 100, x, y } }; });
      calStep("STEP 5 OF 5", [] { float x, y; plat.overLeg(0, &x, &y); plat.loads = { { 100, x, y } }; });
      CHECK(waitFor("Calibrated"), "calibration didn't succeed");
      tapText("Save");
      CHECK(cells::calibrated() && screen() == "page", "Save didn't save / go back");
      plat.loads.clear();
      goHome();
      step(1500);
      CHECK(has("SCALE") && weightText() == "0.0", "after calibrating, empty reads %s", weightText().c_str());
      float worst = 0;
      const float spots[4][2] = { { 0, 0 }, { 0.6f, 0.1f }, { -0.3f, 0.5f }, { 0.1f, -0.65f } };
      for (auto& p : spots) {
        plat.loads = { { 200, p[0], p[1] } };
        step(1500);
        worst = fmaxf(worst, fabsf(scale::grams() - 200));
      }
      CHECK(worst <= 0.1f, "200 g around the platform: worst error %.2f g", worst);
  } },

  { "calibration_rejects_same_leg_and_movement", [] {
      step(1500);
      openRow("Calibrate");
      tapText("Start");
      calStep("STEP 1 OF 5", [] { plat.loads.clear(); });
      calStep("STEP 2 OF 5", [] { plat.loads = { { 100, 0, 0 } }; });
      calStep("STEP 3 OF 5", [] { float x, y; plat.overLeg(1, &x, &y); plat.loads = { { 100, x, y } }; });
      calStep("STEP 4 OF 5", [] { float x, y; plat.overLeg(1, &x, &y); plat.loads = { { 100, x, y } }; });   // same leg
      CHECK(waitFor("That's the same leg as before"), "same leg not rejected");
      CHECK(has("STEP 4 OF 5"), "moved on despite the same leg");
      float x, y;
      plat.overLeg(2, &x, &y);
      plat.loads = { { 100, x, y } };
      step(400);
      tapText("Try again");
      step(1500);                              // into the capture...
      plat.loads = { { 100, x, y }, { 10, 0, 0 } };   // ...and something gets added
      CHECK(waitFor("It moved: keep it still"), "movement during a capture not caught");
      CHECK(!cells::calibrated(), "a failed walkthrough saved something");
  } },

  { "calibration_weight_edit_and_cancel", [] {
      step(1500);
      openRow("Calibrate");
      tapText("100 g  " LV_SYMBOL_EDIT);
      CHECK(screen() == "editor" && has("CAL WEIGHT"), "weight editor didn't open");
      tapText(LV_SYMBOL_PLUS);
      tapText(LV_SYMBOL_OK);
      CHECK(screen() == "cal" && has("105 g  " LV_SYMBOL_EDIT), "didn't return to the walkthrough with 105 g");
      CHECK(settings.calWeightG == 105, "weight not saved (%d)", settings.calWeightG);
      tapText("Start");
      CHECK(waitFor("STEP 1 OF 5"), "didn't start");
      swipeBack();
      CHECK(screen() == "page", "swipe didn't cancel the walkthrough (%s)", screen().c_str());
      CHECK(!cells::calibrated(), "cancelling saved a calibration");
  } },
};

// ---------------------------------------------------------------------------
// Monkey: random touches and pours everywhere, invariants checked as it goes
// ---------------------------------------------------------------------------
static uint32_t rng = 1;
static uint32_t rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static int rr(int lo, int hi) { return lo + (int)(rnd() % (uint32_t)(hi - lo + 1)); }
static void rndPoint(int* x, int* y) {
  do { *x = rr(0, W - 1); *y = rr(0, H - 1); } while (hypotf(*x - (float)CX, *y - (float)CY) > W / 2 - 4);
}

static void monkey(uint32_t seed, int actions) {
  rng = seed * 2654435761u + 1;
  std::map<std::string, int> seen;
  bool reported = false;
  int tick = 0;
  stepHook = [&] {
    if (reported || ++tick % 20) return;
    Settings copy = settings;
    settingsSanitize();
    if (memcmp(&copy, &settings, sizeof(Settings)) != 0) { CHECK(false, "seed %u: a setting went out of range", seed); reported = true; }
  };
  for (int a = 0; a < actions && !reported; a++) {
    seen[screen()]++;
    const int k = rr(0, 99);
    int x, y, x2, y2;
    if (k < 35) { rndPoint(&x, &y); tap(x, y, rr(30, 200)); }
    else if (k < 55) {
      auto ls = labels();
      std::vector<Lbl> ok;
      for (auto& l : ls) if (hypotf(l.cx - (float)CX, l.cy - (float)CY) < W / 2 - 20) ok.push_back(l);
      if (!ok.empty()) { auto& l = ok[rnd() % ok.size()]; tap(l.cx + rr(-6, 6), l.cy + rr(-5, 5)); }
    }
    else if (k < 70) { rndPoint(&x, &y); rndPoint(&x2, &y2); drag(x, y, x2, y2, rr(3, 20), rr(8, 40)); }
    else if (k < 75) { rndPoint(&x, &y); tap(x, y, rr(600, 3000)); }
    else if (k < 80) pour((float)rr(-20, 80), rr(1, 15));
    else if (k < 83) {                                  // put something down or take it away
      if (plat.loads.size() > 2 && rr(0, 1)) plat.loads.pop_back();
      else plat.loads.push_back({ (float)rr(5, 400), rr(-60, 60) / 100.0f, rr(-60, 60) / 100.0f });
      step(rr(100, 1500));
    }
    else if (k < 88) step(rr(0, 3000));
    else if (k < 93) { rndPoint(&x, &y); for (int i = 0; i < 2; i++) { tx = x; ty = y; tdown = true; step(50); tdown = false; step(rr(60, 200)); } }
    else {
      static const char* rows[] = { "Auto timer", "Overtime", "Resolution", "Ratio", "Accent", "Brightness", "Sleep after", "Battery", "Reset settings",
                                    "Calibrate", "Load cells" };
      openRow(rows[rnd() % (sizeof(rows) / sizeof(rows[0]))]);
    }
    if (a % 150 == 149 && !reported) {
      goHome();
      CHECK(screen() == "home", "seed %u: couldn't get home (stuck on %s)", seed, screen().c_str());
      CHECK(!linkOn, "seed %u: Bluetooth left on after leaving the phone screen", seed);
      CHECK(openSettings(), "seed %u: gear stopped opening settings", seed);
      goHome();
    }
  }
  stepHook = nullptr;
  printf("    %d actions, %.0f s simulated, screens:", actions, fakeMs / 1000.0);
  for (auto& kv : seen) printf(" %s=%d", kv.first.c_str(), kv.second);
  printf("\n");
}

// ---------------------------------------------------------------------------
static int runOne(const Test& t, bool calibrated) {
  plat = Platform();
  plat.loads = { { 300, 0, 0 }, { 0, 0, 0 } };   // server and dripper, plus water to come
  if (t.name && strstr(t.name, "no_load_cells")) plat.present = 0;
  lv_init();
  lv_tick_set_cb(millis);
  lv_display_t* disp = lv_display_create(W, H);
  lv_display_set_flush_cb(disp, flushCb);
  lv_display_set_buffers(disp, drawBuf, nullptr, sizeof(drawBuf), LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_indev_t* indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, touchCb);
  settingsLoad();
  recipesLoad();
  cells::begin();
  if (calibrated) calibrateDirect();
  scale::begin();
  scale::tareWhenStable();
  uiBegin();
  step(20);
  t.fn();
  return fails;
}

static std::vector<std::string> monkeyNames;
int main(int argc, char** argv) {
  setvbuf(stdout, nullptr, _IONBF, 0);
  const int seeds = getenv("MONKEY_SEEDS") ? atoi(getenv("MONKEY_SEEDS")) : 5;
  const int actions = getenv("MONKEY_ACTIONS") ? atoi(getenv("MONKEY_ACTIONS")) : 1000;
  monkeyNames.reserve(seeds);   // names are referenced by pointer
  for (int sd = 1; sd <= seeds; sd++) {
    monkeyNames.push_back("monkey_seed_" + std::to_string(sd));
    tests.push_back({ monkeyNames.back().c_str(), [sd, actions] { monkey(sd, actions); } });
  }
  int passed = 0, failed = 0;
  const size_t calFirst = tests.size();
  for (auto& t : calTests) tests.push_back(t);
  for (size_t ti = 0; ti < tests.size(); ti++) {
    auto& t = tests[ti];
    const bool calibrated = ti < calFirst;   // calibration tests start uncalibrated
    if (argc > 1 && strcmp(argv[1], t.name) != 0) continue;
    printf("%-44s", t.name);
    pid_t pid = fork();
    if (pid == 0) {
      alarm(120);
      printf("\n");
      int f = runOne(t, calibrated);
      _exit(f ? 1 : 0);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    bool ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    if (WIFSIGNALED(status)) printf("    CRASH/TIMEOUT (signal %d)\n", WTERMSIG(status));
    printf("    => %s\n", ok ? "pass" : "FAIL");
    ok ? passed++ : failed++;
  }
  printf("\n%d passed, %d failed\n", passed, failed);
  return failed ? 1 : 0;
}
