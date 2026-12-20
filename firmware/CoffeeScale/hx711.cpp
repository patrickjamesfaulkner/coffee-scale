#include "hx711.h"
#include <Arduino.h>
#include <atomic>
#include <driver/gpio.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "config.h"

static const gpio_num_t HX_SCK = (gpio_num_t)PIN_HX_SCK;
static const gpio_num_t HX_DOUT[CELL_COUNT] = { (gpio_num_t)PIN_HX_DOUT_A, (gpio_num_t)PIN_HX_DOUT_B,
                                             (gpio_num_t)PIN_HX_DOUT_C };

static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static std::atomic<uint8_t> presentMask{0};
static std::atomic<bool> wantSleep{false};

// Single-producer (task) / single-consumer (loop) ring of readings
static constexpr uint32_t RING = 32;
static LoadSample ring[RING];
static std::atomic<uint32_t> head{0}, tail{0};

static bool isReady(int i) { return gpio_get_level(HX_DOUT[i]) == 0; }   // HX_DOUT goes low when data is ready

// Clock 24 bits out of all three chips at once, then a 25th pulse to select
// channel A at gain 128 for the next conversion. Interrupts are off for the
// ~60 us this takes: if HX_SCK stayed high for over 60 us the chips would power down.
static void readAll(int32_t out[CELL_COUNT]) {
  uint32_t v[CELL_COUNT] = { 0, 0, 0 };
  portENTER_CRITICAL(&mux);
  for (int bit = 0; bit < 24; bit++) {
    gpio_set_level(HX_SCK, 1);
    delayMicroseconds(1);
    for (int i = 0; i < CELL_COUNT; i++) v[i] = (v[i] << 1) | (uint32_t)gpio_get_level(HX_DOUT[i]);
    gpio_set_level(HX_SCK, 0);
    delayMicroseconds(1);
  }
  gpio_set_level(HX_SCK, 1);
  delayMicroseconds(1);
  gpio_set_level(HX_SCK, 0);
  portEXIT_CRITICAL(&mux);
  for (int i = 0; i < CELL_COUNT; i++) out[i] = (v[i] & 0x800000) ? (int32_t)(v[i] | 0xFF000000u) : (int32_t)v[i];
}

// A cell counts as present if its HX_DOUT goes low (data ready) within the time window
static uint8_t detect(uint32_t windowMs) {
  uint8_t seen = 0;
  const uint32_t start = millis();
  while (millis() - start < windowMs && seen != 0x07) {
    for (int i = 0; i < CELL_COUNT; i++)
      if (isReady(i)) seen |= 1 << i;
    vTaskDelay(1);
  }
  return seen;
}

static void task(void*) {
  bool asleep = false;
  uint32_t waitingSince = millis(), lastDetect = millis();
  for (;;) {
    if (wantSleep.load() != asleep) {           // the task owns HX_SCK, so sleep/wake happen here
      asleep = wantSleep.load();
      gpio_set_level(HX_SCK, asleep ? 1 : 0);       // HX_SCK held high > 60 us = power down
      if (!asleep) vTaskDelay(pdMS_TO_TICKS(HX_SETTLE_MS));   // settle after power-up
      waitingSince = millis();
    }
    if (asleep) { vTaskDelay(pdMS_TO_TICKS(20)); continue; }

    uint8_t mask = presentMask.load();
    if (mask != 0x07 && millis() - lastDetect > 2000) {   // look again for missing cells
      lastDetect = millis();
      for (int i = 0; i < CELL_COUNT; i++)
        if (!(mask & (1 << i)) && isReady(i)) mask |= 1 << i;
      presentMask.store(mask);
    }
    if (!mask) { vTaskDelay(pdMS_TO_TICKS(20)); continue; }

    bool ready = true;
    for (int i = 0; i < CELL_COUNT; i++)
      if ((mask & (1 << i)) && !isReady(i)) ready = false;
    if (!ready) {
      if (millis() - waitingSince > HX_TIMEOUT_MS) {      // one chip stopped answering: drop it
        for (int i = 0; i < CELL_COUNT; i++)
          if ((mask & (1 << i)) && !isReady(i)) mask &= ~(1 << i);
        presentMask.store(mask);
        waitingSince = millis();
      }
      vTaskDelay(1);
      continue;
    }

    LoadSample s;
    readAll(s.raw);
    s.ms = millis();
    s.present = mask;
    s.saturated = 0;
    for (int i = 0; i < CELL_COUNT; i++) {
      if (!(mask & (1 << i))) s.raw[i] = 0;
      else if (s.raw[i] >= 0x7FFFFF || s.raw[i] <= -0x800000) s.saturated |= 1 << i;
    }
    const uint32_t h = head.load();
    if (h - tail.load() < RING) {                 // if the loop falls behind, newest readings are dropped
      ring[h % RING] = s;
      head.store(h + 1);
    }
    waitingSince = millis();
    vTaskDelay(1);
  }
}

void hx711::begin() {
  gpio_reset_pin(HX_SCK);
  gpio_set_direction(HX_SCK, GPIO_MODE_OUTPUT);
  gpio_set_level(HX_SCK, 0);
  for (int i = 0; i < CELL_COUNT; i++) {
    gpio_reset_pin(HX_DOUT[i]);
    gpio_set_direction(HX_DOUT[i], GPIO_MODE_INPUT);
    gpio_set_pull_mode(HX_DOUT[i], GPIO_PULLUP_ONLY);   // a missing chip reads "not ready"
  }
  presentMask.store(detect(HX_DETECT_MS));
  xTaskCreatePinnedToCore(task, "hx711", 4096, nullptr, 5, nullptr, 0);
}

bool hx711::read(LoadSample* s) {
  const uint32_t t = tail.load();
  if (t == head.load()) return false;
  *s = ring[t % RING];
  tail.store(t + 1);
  return true;
}

uint8_t hx711::present() { return presentMask.load(); }
void hx711::sleep() { wantSleep.store(true); }
void hx711::wake() { wantSleep.store(false); }
