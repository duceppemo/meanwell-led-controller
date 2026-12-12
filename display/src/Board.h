#pragma once
// ESP32-2432S028 "cheap yellow display". The board is sold with an ST7789 or an ILI9341
// screen controller on the same pins (HSPI); begin() reads its ID and picks the driver.
// The XPT2046 resistive touch is on its own VSPI bus and is read by Touch.cpp, for its
// pressure measurement.
#define LGFX_USE_V1
#include <Arduino.h>
#include <Preferences.h>
#include <LovyanGFX.hpp>

static const int TFT_SCLK = 14, TFT_MOSI = 13, TFT_MISO = 12, TFT_CS = 15, TFT_DC = 2, TFT_BL = 21;
static const int TP_SCLK = 25, TP_MOSI = 32, TP_MISO = 39, TP_CS = 33, TP_IRQ = 36;
static const int PIN_BOOT = 0;    // BOOT button: hold 5 s for Wi-Fi setup

class CydDisplay : public lgfx::LGFX_Device {
  lgfx::Panel_ST7789  m_st7789;
  lgfx::Panel_ILI9341 m_ili9341;
  lgfx::Bus_SPI       m_bus;

  // First four bytes a screen register returns, lowest byte first. The bus must be running.
  uint32_t readReg(uint8_t cmd) {
    m_bus.beginTransaction();
    digitalWrite(TFT_CS, HIGH); m_bus.writeCommand(0, 8); m_bus.wait();
    digitalWrite(TFT_CS, LOW);  m_bus.writeCommand(cmd, 8);
    m_bus.beginRead(1);         // one dummy clock before the data
    uint32_t r = 0;
    for (int i = 0; i < 4; i++) r |= (m_bus.readData(8) & 0xFF) << (i * 8);
    m_bus.endTransaction();
    digitalWrite(TFT_CS, HIGH);
    return r;
  }

 public:
  enum Driver : uint8_t { Auto = 0, ST7789 = 1, ILI9341 = 2 };
  uint32_t id = 0, status = 0;   // registers 04 (ID) and 09 (status), as read at start-up
  Driver   forced = Auto;        // saved choice (serial console "lcd"), Auto = by ID
  bool     isIli9341 = false, inverted = false;

  CydDisplay() {
    auto c = m_bus.config();
    c.spi_host = HSPI_HOST;
    c.spi_mode = 0;
    c.freq_write = 40000000;
    c.freq_read = 16000000;
    c.spi_3wire = false;
    c.use_lock = true;
    c.dma_channel = SPI_DMA_CH_AUTO;
    c.pin_sclk = TFT_SCLK; c.pin_mosi = TFT_MOSI; c.pin_miso = TFT_MISO; c.pin_dc = TFT_DC;
    m_bus.config(c);
  }

  bool begin() {
    Preferences p;
    if (p.begin("lcd", false)) {   // not read-only: that logs an error until the first save
      forced = (Driver)p.getUChar("driver", Auto);
      inverted = p.getBool("invert", false);
      p.end();
    }

    pinMode(TFT_CS, OUTPUT); digitalWrite(TFT_CS, HIGH);
    m_bus.init();
    id = readReg(0x04); status = readReg(0x09);
    m_bus.release();
    // The ST7789's ID starts with 85; the ILI9341 answers 00 00 00.
    isIli9341 = forced == Auto ? (id & 0xFF) != 0x85 : forced == ILI9341;

    lgfx::Panel_LCD* panel = isIli9341 ? (lgfx::Panel_LCD*)&m_ili9341 : (lgfx::Panel_LCD*)&m_st7789;
    panel->setBus(&m_bus);
    auto c = panel->config();
    c.pin_cs = TFT_CS; c.pin_rst = -1; c.pin_busy = -1;
    c.panel_width = 240; c.panel_height = 320;
    c.memory_width = 240; c.memory_height = 320;
    c.offset_x = 0; c.offset_y = 0;
    c.offset_rotation = isIli9341 ? 2 : 0;   // so both are the same way up in the case
    c.readable = true;
    c.invert = inverted;
    c.rgb_order = false;
    c.dlen_16bit = false;
    c.bus_shared = false;
    panel->config(c);
    setPanel(panel);
    return init();
  }

  void printInfo() {
    Serial.printf("screen: %s%s, inversion %s (ID %02X %02X %02X, status %08lX)\n", isIli9341 ? "ILI9341" : "ST7789",
                  forced == Auto ? "" : " (forced)", inverted ? "on" : "off",
                  (unsigned)(id & 0xFF), (unsigned)(id >> 8 & 0xFF), (unsigned)(id >> 16 & 0xFF), (unsigned long)status);
  }
  static void save(Driver d, bool inv) {
    Preferences p;
    if (p.begin("lcd", false)) { p.putUChar("driver", d); p.putBool("invert", inv); p.end(); }
  }
};

extern CydDisplay* gfx;

// RGB888 -> RGB565. LovyanGFX reads a uint16_t colour as RGB565.
static constexpr uint16_t rgb(uint32_t c) {
  return (uint16_t)((((c >> 16) & 0xF8) << 8) | (((c >> 8) & 0xFC) << 3) | ((c & 0xFF) >> 3));
}
