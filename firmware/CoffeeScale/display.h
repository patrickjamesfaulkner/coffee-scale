// Display, touch and LVGL glue for the Waveshare ESP32-S3-Touch-AMOLED-1.75
#pragma once

void displayBegin();                 // panel + touch + LVGL (after power::begin())
void displaySetBrightness(int pct);  // 0-100
void displaySleep(bool sleep);       // panel off/on (the touch controller stays awake to wake us)
