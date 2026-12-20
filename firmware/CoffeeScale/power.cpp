#include "power.h"
#include <Arduino.h>
#include <Wire.h>
#define XPOWERS_CHIP_AXP2101
#include <XPowersLib.h>
#include "config.h"

static XPowersPMU pmu;
static bool pmuOk = false;
static int battPct = -1;
static bool isCharging = false, onUsb = false;
static uint32_t lastBattMs = 0, lastKeyMs = 0;
static bool keyDown = false, keyEvent = false;
static uint32_t keyDownMs = 0;

static uint8_t chargeSetting(int ma) {
  switch (ma) {
    case 100: return XPOWERS_AXP2101_CHG_CUR_100MA;
    case 125: return XPOWERS_AXP2101_CHG_CUR_125MA;
    case 150: return XPOWERS_AXP2101_CHG_CUR_150MA;
    case 175: return XPOWERS_AXP2101_CHG_CUR_175MA;
    case 300: return XPOWERS_AXP2101_CHG_CUR_300MA;
    case 400: return XPOWERS_AXP2101_CHG_CUR_400MA;
    case 500: return XPOWERS_AXP2101_CHG_CUR_500MA;
    default:  return XPOWERS_AXP2101_CHG_CUR_200MA;
  }
}

// TCA9554 input register: bit 4 is SYS_OUT, high while the PWR button is held
static bool readKey() {
  Wire.beginTransmission(I2C_ADDR_IOEXP);
  Wire.write(0x00);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(I2C_ADDR_IOEXP, 1) != 1) return false;
  return (Wire.read() >> IOEXP_PWR_KEY) & 1;
}

static void readBattery() {
  if (!pmuOk) return;
  onUsb = pmu.isVbusIn();
  isCharging = pmu.isCharging();
  battPct = pmu.isBatteryConnect() ? pmu.getBatteryPercent() : -1;
}

bool power::begin() {
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);
  pmuOk = pmu.begin(Wire, I2C_ADDR_PMU, PIN_I2C_SDA, PIN_I2C_SCL);
  if (pmuOk) {
    pmu.setChargerConstantCurr(chargeSetting(BATTERY_CHARGE_MA));   // gentle on a small LiPo
    pmu.setChargeTargetVoltage(XPOWERS_AXP2101_CHG_VOL_4V2);
    pmu.setPowerKeyPressOffTime(XPOWERS_POWEROFF_4S);              // hold PWR 4 s = off
    pmu.enableBattDetection();
    pmu.enableBattVoltageMeasure();
    pmu.enableVbusVoltageMeasure();
    pmu.enableSystemVoltageMeasure();
    readBattery();
  }
  return pmuOk;
}

void power::update() {
  const uint32_t now = millis();
  if (now - lastBattMs >= 2000) {
    lastBattMs = now;
    readBattery();
  }
  if (now - lastKeyMs >= 30) {          // poll the PWR button
    lastKeyMs = now;
    const bool down = readKey();
    if (down && !keyDown) keyDownMs = now;
    if (!down && keyDown && now - keyDownMs < 1500) keyEvent = true;   // short press
    keyDown = down;
  }
}

int power::batteryPct() { return battPct; }
bool power::charging() { return isCharging; }
bool power::usbPower() { return onUsb; }

bool power::takeKeyPress() {
  const bool e = keyEvent;
  keyEvent = false;
  return e;
}
