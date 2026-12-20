// Power: AXP2101 battery/charging and the PWR button (read through the TCA9554 expander)
#pragma once

namespace power {
  bool begin();             // starts I2C; call before displayBegin()
  void update();            // call every loop

  int batteryPct();         // 0-100, or -1 if no battery is connected
  bool charging();
  bool usbPower();

  bool takeKeyPress();      // true once after each short press of PWR
}
