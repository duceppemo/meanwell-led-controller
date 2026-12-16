#pragma once
// Default pin map per target. Channel pins are only defaults: they are
// editable from the web UI (Settings > Channels) and stored in NVS.
#if defined(BOARD_XIAO_C3)
  // Seeed Studio XIAO ESP32-C3, one board per driver. D0 (GPIO 2) and D8/D9 (GPIO 8/9)
  // are strapping pins: not used for outputs. GPIO 0/1 are not broken out on the XIAO.
  #define MAX_CHANNELS   3
  #define DEFAULT_CH_PINS {3, 7, 10}            // D1, D5, D10
  #define DEFAULT_NUM_CHANNELS 1                // one driver per board; raise in Settings if needed
  #define DEFAULT_INVERT true                   // every level-shift stage in HARDWARE.md inverts
  #define DEFAULT_KNOB_A   4   // D2  rotary encoder A
  #define DEFAULT_KNOB_B   5   // D3  rotary encoder B
  #define DEFAULT_KNOB_BTN 6   // D4  encoder push switch
  #define PIN_ONEWIRE    -1    // no DS18B20 by default: D6 is the SHT31-D's SDA
  #define PIN_I2C_SDA    21    // D6  SHT31-D temperature / humidity sensor
  #define PIN_I2C_SCL    20    // D7  (a relay, if added, can use D5 with one channel)
  #define PIN_STATUS_LED -1    // the XIAO has no user LED
  #define PIN_BUTTON     9     // BOOT button (D9)
#elif defined(BOARD_XIAO_S3)
  // Seeed Studio XIAO ESP32-S3: same footprint as the C3, so every function keeps its
  // D-pin and the board drops into the same perfboard / PCB. D-pin to GPIO differs:
  // D0 1, D1 2, D2 3, D3 4, D4 5, D5 6, D6 43, D7 44, D8 7, D9 8, D10 9.
  // GPIO 3 (D2) is a strapping pin, but only read for JTAG selection when an eFuse is
  // burned; the encoder's pull-up keeps it high at boot anyway. GPIO 43 (D6) is U0TXD:
  // it carries the ROM boot log, as D6 does on the C3, so keep it for I2C, not a switch.
  #define MAX_CHANNELS   3
  #define DEFAULT_CH_PINS {2, 6, 9}             // D1, D5, D10
  #define DEFAULT_NUM_CHANNELS 1
  #define DEFAULT_INVERT true
  #define DEFAULT_KNOB_A   3   // D2
  #define DEFAULT_KNOB_B   4   // D3
  #define DEFAULT_KNOB_BTN 5   // D4
  #define PIN_ONEWIRE    -1    // D6 is the SHT31-D's SDA
  #define PIN_I2C_SDA    43    // D6
  #define PIN_I2C_SCL    44    // D7
  #define PIN_STATUS_LED 21    // orange user LED, lit when the pin is low
  #define STATUS_LED_ACTIVE_LOW 1
  #define PIN_BUTTON     0     // BOOT button (on the board, not broken out)
#elif defined(BOARD_ESP32_C3)
  #define MAX_CHANNELS   6
  // GPIO 2, 8, 9 are strapping pins on the C3: not used for outputs.
  #define DEFAULT_CH_PINS {3, 4, 5, 6, 7, 10}
  #define PIN_ONEWIRE    1
  #define PIN_STATUS_LED -1    // DevKitM-1 has an addressable RGB LED on GPIO 8 -> driven via RGB_BUILTIN
  #define STATUS_RGB     1
  #define PIN_BUTTON     9     // BOOT button
#elif defined(BOARD_ESP32_S3)
  #define MAX_CHANNELS   8
  #define DEFAULT_CH_PINS {4, 5, 6, 7, 15, 16, 17, 18}
  #define PIN_ONEWIRE    8
  #define PIN_STATUS_LED -1    // DevKitC-1 has an addressable RGB LED on GPIO 48 -> driven via RGB_BUILTIN
  #define STATUS_RGB     1
  #define PIN_BUTTON     0
#else
  #define MAX_CHANNELS   8
  // GPIO 12 is a strapping pin (MTDI) and GPIO 0/2/15 affect boot: not used for outputs.
  #define DEFAULT_CH_PINS {25, 26, 27, 22, 32, 33, 13, 23}   // not 14: it pulses during boot
  #define PIN_ONEWIRE    4
  #define PIN_STATUS_LED 2
  #define PIN_BUTTON     0     // BOOT button: hold 5 s = start AP, 15 s = factory reset
#endif

#ifndef DEFAULT_NUM_CHANNELS
  #define DEFAULT_NUM_CHANNELS 4
#endif
// Rotary encoder knob: off by default except on the XIAO, so it cannot collide with
// channel pins on the bigger boards. Set the pins in Settings -> Knob.
#ifndef DEFAULT_INVERT
  #define DEFAULT_INVERT false                  // tick Invert in Settings for an inverting stage
#endif
#ifndef PIN_I2C_SDA          // SHT31-D: off by default on the bigger boards; set the pins in Settings
  #define PIN_I2C_SDA    -1
  #define PIN_I2C_SCL    -1
#endif
#ifndef DEFAULT_KNOB_A
  #define DEFAULT_KNOB_A   -1
  #define DEFAULT_KNOB_B   -1
  #define DEFAULT_KNOB_BTN -1
#endif

#define MAX_PROFILES   5      // "modes" like seedling / veg / bloom ...
#define MAX_POINTS     16     // schedule points per channel per profile
