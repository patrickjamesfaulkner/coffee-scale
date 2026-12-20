// Coffee scale
//
// Waveshare ESP32-S3-Touch-AMOLED-1.75 + 3 load cells (one HX711 each)
//
//please ignore patricks bad code
// Libraries: lvgl 9.2.2, LovyanGFX 1.3.x, SensorLib 0.3.1, XPowersLib 0.2.6
//            (copy extras/lv_conf.h next to the lvgl library folder)
// Board:     ESP32S3 Dev Module, USB CDC On Boot: Enabled, Flash Size: 16MB,
//            Partition: 16M Flash (3MB APP/9.9MB FATFS), PSRAM: OPI PSRAM
// See README.md for wiring and build steps.

#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include <esp_task_wdt.h>
#include <lvgl.h>
#include "cells.h"
#include "config.h"
#include "console.h"
#include "display.h"
#include "hx711.h"
#include "phonelink.h"
#include "power.h"
#include "recipes.h"
#include "scale.h"
#include "settings.h"
#include "ui.h"
#include "weigh.h"

static bool dimmed = false;

// Recipe commands typed over USB (Arduino Serial Monitor, 115200, newline): see console.h
static void consolePrint(const char* text) { Serial.println(text); }
static void pollConsole() {
  static char line[RECIPE_CODE_MAX + 16];
  static size_t len = 0;
  while (Serial.available()) {
    const int c = Serial.read();
    if (c == '\r' || c == '\n') {
      if (len) {
        line[len] = 0;
        consoleLine(line, consolePrint);
        len = 0;
      }
    } else if (len + 1 < sizeof line) {
      line[len++] = (char)c;
    }
  }
}

// Screen off, chip in light sleep until the screen is touched
static void sleepNow() {
  phonelink::stop();                           // Bluetooth off (the phone screen closes on waking)
  displaySleep(true);
  hx711::sleep();                              // amplifiers and load cells off
  esp_task_wdt_delete(nullptr);                // the watchdog doesn't run while asleep
  gpio_wakeup_enable((gpio_num_t)PIN_TOUCH_INT, GPIO_INTR_LOW_LEVEL);
  esp_sleep_enable_gpio_wakeup();
  esp_light_sleep_start();
  esp_task_wdt_add(nullptr);
  hx711::wake();
  displaySleep(false);
  displaySetBrightness(settings.brightness);
  dimmed = false;
  lv_display_trigger_activity(nullptr);
  uiWoke();
}

// Dim after a short while untouched, sleep after the chosen idle time. Never while timing a brew.
static void managePower() {
  if (power::takeKeyPress()) {                 // short press of PWR: sleep now
    sleepNow();
    return;
  }
  const uint32_t idle = lv_display_get_inactive_time(nullptr);
  if (uiBusy()) {
    lv_display_trigger_activity(nullptr);
    return;
  }
  if (!dimmed && idle > DIM_AFTER_MS) {
    displaySetBrightness(min(settings.brightness, DIM_BRIGHTNESS));
    dimmed = true;
  } else if (dimmed && idle < DIM_AFTER_MS) {
    displaySetBrightness(settings.brightness);
    dimmed = false;
  }
  if (settings.sleepMin > 0 && idle > (uint32_t)settings.sleepMin * 60000UL) sleepNow();
}

void setup() {
  Serial.begin(115200);         // USB: recipe commands (type help)
  power::begin();               // I2C bus, battery charging limits, PWR button
  settingsLoad();
  recipesLoad();
  displayBegin();
  cells::begin();               // saved calibration
  hx711::begin();               // finds the amplifiers and starts reading them on core 0
  scale::begin();
  scale::tareWhenStable();      // zero at power-on, like any kitchen scale
  uiBegin();
  lv_timer_handler();           // draw the first frame...
  displaySetBrightness(settings.brightness);   // ...then light the screen

  // Reset the chip if loop() ever stalls
  esp_task_wdt_config_t wdt = { .timeout_ms = WATCHDOG_MS, .idle_core_mask = 0, .trigger_panic = true };
  if (esp_task_wdt_reconfigure(&wdt) != ESP_OK) esp_task_wdt_init(&wdt);
  esp_task_wdt_add(nullptr);
}

void loop() {
  power::update();
  pumpReadings();               // load cells -> calibration -> filter
  scale::update(millis());
  lv_timer_handler();
  pollConsole();
  phonelink::poll();
  static uint32_t phoneSeen = 0;               // phone activity counts as use: no dimming or sleep
  if (phonelink::lastActivityMs() != phoneSeen) {
    phoneSeen = phonelink::lastActivityMs();
    lv_display_trigger_activity(nullptr);
  }
  managePower();
  esp_task_wdt_reset();
  delay(5);
}
