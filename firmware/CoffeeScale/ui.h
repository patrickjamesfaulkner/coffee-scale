// LVGL user interface
#pragma once

void uiBegin();     // build all screens and show the home screen
bool uiBusy();      // the brew timer is running (don't go to sleep)
void uiWoke();      // call after waking from sleep
