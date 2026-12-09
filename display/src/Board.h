#pragma once
// ESP32-2432S028 "cheap yellow display", 2-USB revision: ST7789 panel (RGB, no
// inversion) on HSPI, XPT2046 resistive touch on its own VSPI bus.
#define LGFX_USE_V1
#include <Arduino.h>
#include <LovyanGFX.hpp>

static const int TFT_SCLK = 14, TFT_MOSI = 13, TFT_MISO = 12, TFT_CS = 15, TFT_DC = 2, TFT_BL = 21;
static const int TP_SCLK = 25, TP_MOSI = 32, TP_MISO = 39, TP_CS = 33, TP_IRQ = 36;
static const int PIN_BOOT = 0;    // BOOT button: hold 5 s for Wi-Fi setup

class CydDisplay : public lgfx::LGFX_Device {
  lgfx::Panel_ST7789  m_panel;
  lgfx::Bus_SPI       m_bus;
  lgfx::Touch_XPT2046 m_touch;

 public:
  CydDisplay() {
    {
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
    m_panel.setBus(&m_bus);
    {
      auto c = m_panel.config();
      c.pin_cs = TFT_CS; c.pin_rst = -1; c.pin_busy = -1;
      c.panel_width = 240; c.panel_height = 320;
      c.memory_width = 240; c.memory_height = 320;
      c.offset_x = 0; c.offset_y = 0; c.offset_rotation = 0;
      c.readable = true;
      c.invert = false;      // measured on this revision
      c.rgb_order = false;
      c.dlen_16bit = false;
      c.bus_shared = false;
      m_panel.config(c);
    }
    {
      auto c = m_touch.config();
      c.x_min = 0; c.x_max = 4095; c.y_min = 0; c.y_max = 4095;   // raw: Touch.cpp calibrates
      c.pin_int = -1;        // the pen-detect line is checked in Touch.cpp, per the sensitivity setting
      c.bus_shared = false;
      c.offset_rotation = 0;
      c.spi_host = VSPI_HOST;
      c.freq = 1000000;
      c.pin_sclk = TP_SCLK; c.pin_mosi = TP_MOSI; c.pin_miso = TP_MISO; c.pin_cs = TP_CS;
      m_touch.config(c);
      m_panel.setTouch(&m_touch);
    }
    setPanel(&m_panel);
  }
};

extern CydDisplay* gfx;

// RGB888 -> RGB565. LovyanGFX reads a uint16_t colour as RGB565.
static constexpr uint16_t rgb(uint32_t c) {
  return (uint16_t)((((c >> 16) & 0xF8) << 8) | (((c >> 8) & 0xFC) << 3) | ((c & 0xFF) >> 3));
}
