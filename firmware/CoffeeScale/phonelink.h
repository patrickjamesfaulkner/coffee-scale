// Bluetooth (BLE) link for the recipe commands (console.h), using the Nordic UART
// service that BLE terminal apps speak (e.g. Serial Bluetooth Terminal on Android) and
// the recipe web page (web/index.html) uses. Each reply ends with a blank line.
//
// Bluetooth is only on while the scale's phone screen is open. The rest of the time
// the radio is off: no battery drain, nobody else can connect, and the chip can sleep.
#pragma once
#include <stdint.h>

namespace phonelink {
  enum State { OFF, WAITING, CONNECTED, FAILED };

  void start();                   // Bluetooth on, advertising as BLE_NAME
  void stop();                    // disconnect, Bluetooth off
  void poll();                    // call from loop(): runs commands received, sends replies
  State state();
  uint32_t lastActivityMs();      // millis() of the last connect, disconnect or command
  const char* lastReply();        // first line of the reply to the last command ("" if none)
}
