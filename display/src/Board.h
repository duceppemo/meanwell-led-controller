#pragma once
// ESP32-2432S028 "cheap yellow display", 2-USB revision: ST7789 panel (RGB, no
// inversion) on HSPI. The XPT2046 resistive touch is on its own VSPI bus and is read
// by Touch.cpp, for its pressure measurement.
#define LGFX_USE_V1
#include <Arduino.h>
#include <LovyanGFX.hpp>

static const int TFT_SCLK = 14, TFT_MOSI = 13, TFT_MISO = 12, TFT_CS = 15, TFT_DC = 2, TFT_BL = 21;
static const int TP_SCLK = 25, TP_MOSI = 32, TP_MISO = 39, TP_CS = 33, TP_IRQ = 36;
static const int PIN_BOOT = 0;    // BOOT button: hold 5 s for Wi-Fi setup

class CydDisplay : public lgfx::LGFX_Device {
  lgfx::Panel_ST7789  m_panel;
  lgfx::Bus_SPI       m_bus;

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
    setPanel(&m_panel);
  }
};

extern CydDisplay* gfx;

// RGB888 -> RGB565. LovyanGFX reads a uint16_t colour as RGB565.
static constexpr uint16_t rgb(uint32_t c) {
  return (uint16_t)((((c >> 16) & 0xF8) << 8) | (((c >> 8) & 0xFC) << 3) | ((c & 0xFF) >> 3));
}
