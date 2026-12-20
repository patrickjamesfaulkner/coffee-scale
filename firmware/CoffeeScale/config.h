// Coffee scale - hardware configuration
// Board: Waveshare ESP32-S3-Touch-AMOLED-1.75 (ESP32-S3R8, 466x466 CO5300 AMOLED over
// QSPI, CST9217 touch, AXP2101 power management, TCA9554 I/O expander).
// Pins are from Waveshare's schematic (ESP32-S3-Touch-AMOLED-1.75.pdf, GPIO table).
#pragma once

// ---------------------------------------------------------------------------
// On-board parts (fixed by the board)
// ---------------------------------------------------------------------------
#define LCD_W            466
#define LCD_H            466
#define PIN_LCD_CS       12
#define PIN_LCD_SCLK     38
#define PIN_LCD_SIO0     4
#define PIN_LCD_SIO1     5
#define PIN_LCD_SIO2     6
#define PIN_LCD_SIO3     7
#define PIN_LCD_RST      39
#define PIN_LCD_TE       13
#define LCD_COL_OFFSET   6         // the panel's first visible column (from Waveshare's driver setup)

#define PIN_I2C_SDA      15        // shared: touch, power chip, I/O expander, RTC, IMU, audio codec
#define PIN_I2C_SCL      14
#define PIN_TOUCH_INT    11        // also wakes the scale from sleep
#define PIN_TOUCH_RST    40

#define I2C_ADDR_TOUCH   0x5A      // CST9217
#define I2C_ADDR_PMU     0x34      // AXP2101
#define I2C_ADDR_IOEXP   0x20      // TCA9554 (A0-A2 tied low)
#define IOEXP_PWR_KEY    4         // expander input 4 = SYS_OUT: high while PWR is held

// ---------------------------------------------------------------------------
// 8-pin header H2 (2.54 mm):
//   1 VBUS (5 V, only on USB)   2 GND   3 VCC3V3   4 U0TXD/GPIO43
//   5 U0RXD/GPIO44   6 GPIO16   7 GPIO17   8 GPIO18
// Load cell amplifiers (HX711 x3), all powered from pin 3 (3.3 V) and pin 2 (GND).
// They sit in the base, on a GX12 7-pin cable: 1 3.3 V, 2 SCK, 3 data A, 4 GND,
// 5 data B, 6 data C, 7 spare. Clock and data each have 100 ohms at the module end.
// ---------------------------------------------------------------------------
#define PIN_HX_SCK       16        // header pin 6: clock, shared by all three HX711s
#define PIN_HX_DOUT_A    17        // header pin 7: data, load cell A
#define PIN_HX_DOUT_B    18        // header pin 8: data, load cell B
#define PIN_HX_DOUT_C    44        // header pin 5 (U0RXD): data, load cell C
// Header pin 4 (U0TXD/GPIO43) is left free: it prints boot messages at power-up.

// HX711 timing and a rough sensitivity used until the scale is calibrated:
// a 1 mV/V load cell at 3.3 V excitation and gain 128 gives about 2140 counts per gram.
#define HX_COUNTS_PER_G  2140.0f
#define HX_DETECT_MS     600       // look for the amplifiers this long at start-up
#define HX_TIMEOUT_MS    300       // an amplifier silent this long counts as disconnected
#define HX_SETTLE_MS     60        // after power-up (80 samples/s)

// Auto timer "After coffee": a settled addition in this range counts as the coffee
#define COFFEE_MIN_G     8.0f      // lighter: a paper filter
#define COFFEE_MAX_G     50.0f     // heavier: a dripper, server or cup

// ---------------------------------------------------------------------------
// Display tuning
// ---------------------------------------------------------------------------
#define LCD_QSPI_HZ      40000000  // can try 80000000 for faster full-screen redraws
#define LCD_ROTATION     0
#define LVGL_BUF_LINES   40        // two partial render buffers in internal RAM (must be even)

// ---------------------------------------------------------------------------
// Battery. Small LiPos must not charge faster than about 0.5-1C, so keep this at
// or below half the battery's mAh rating. 200 mA suits 400 mAh and up.
// Allowed: 100, 125, 150, 175, 200, 300, 400, 500 (mA).
// ---------------------------------------------------------------------------
#define BATTERY_CHARGE_MA 200

// ---------------------------------------------------------------------------
// Power saving
// ---------------------------------------------------------------------------
#define DIM_AFTER_MS      30000    // dim the screen after this long untouched
#define DIM_BRIGHTNESS    15       // percent

// Bluetooth name the phone sees (only while the phone screen is open)
#define BLE_NAME         "Coffee Scale"

#define WATCHDOG_MS       3000
#define FIRMWARE_VERSION  "0.1.0"
