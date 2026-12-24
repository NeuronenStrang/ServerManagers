// LilyGO T-Display-S3 (ESP32-S3, ST7789 170x320, 8-bit parallel bus)
#pragma once

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

// --- Pins --------------------------------------------------------------------
#define PIN_POWER_ON   15   // must be HIGH, otherwise LCD/backlight stay dark on battery
#define PIN_BUTTON_1    0   // BOOT button (left)
#define PIN_BUTTON_2   14   // KEY button (right)
#define PIN_BAT_VOLT    4   // battery voltage through a 1:2 divider
#define PIN_LCD_BL     38   // backlight driver enable

// Backlight: the T-Display-S3 uses an AW9364 LED driver with 16 brightness
// levels, set by counting short low pulses on its enable pin. PWM must not be
// used: every PWM edge counts as a step, so the brightness ends up random.
class Backlight {
  uint8_t _level = 0;   // 0 = off, 1..16
  portMUX_TYPE _mux = portMUX_INITIALIZER_UNLOCKED;

public:
  static constexpr uint8_t MAX = 16;

  void begin() {
    pinMode(PIN_LCD_BL, OUTPUT);
    digitalWrite(PIN_LCD_BL, LOW);   // >2.5 ms low resets the driver
    delay(4);
    _level = 0;
  }
  uint8_t level() const { return _level; }

  void set(uint8_t value) {
    if (value > MAX) value = MAX;
    if (value == _level) return;
    if (value == 0) {
      digitalWrite(PIN_LCD_BL, LOW);
      delay(4);
      _level = 0;
      return;
    }
    if (_level == 0) {               // switching on starts at the brightest level
      digitalWrite(PIN_LCD_BL, HIGH);
      delayMicroseconds(40);
      _level = MAX;
    }
    int pulses = (MAX + _level - value) % MAX;   // each pulse: one level darker, 1 wraps to 16
    for (int i = 0; i < pulses; i++) {
      portENTER_CRITICAL(&_mux);
      digitalWrite(PIN_LCD_BL, LOW);
      delayMicroseconds(1);
      digitalWrite(PIN_LCD_BL, HIGH);
      portEXIT_CRITICAL(&_mux);
      delayMicroseconds(1);
    }
    _level = value;
  }
};

class LGFX_TDisplayS3 : public lgfx::LGFX_Device {
  lgfx::Panel_ST7789  _panel;
  lgfx::Bus_Parallel8 _bus;

public:
  LGFX_TDisplayS3() {
    {
      auto cfg = _bus.config();
      cfg.freq_write = 20000000;
      cfg.pin_wr = 8;
      cfg.pin_rd = 9;
      cfg.pin_rs = 7;   // D/C
      cfg.pin_d0 = 39;
      cfg.pin_d1 = 40;
      cfg.pin_d2 = 41;
      cfg.pin_d3 = 42;
      cfg.pin_d4 = 45;
      cfg.pin_d5 = 46;
      cfg.pin_d6 = 47;
      cfg.pin_d7 = 48;
      _bus.config(cfg);
      _panel.setBus(&_bus);
    }
    {
      auto cfg = _panel.config();
      cfg.pin_cs   = 6;
      cfg.pin_rst  = 5;
      cfg.pin_busy = -1;
      cfg.panel_width   = 170;
      cfg.panel_height  = 320;
      cfg.memory_width  = 240;
      cfg.memory_height = 320;
      cfg.offset_x = 35;
      cfg.offset_y = 0;
      cfg.offset_rotation = 0;
      cfg.readable   = false;
      cfg.invert     = true;
      cfg.rgb_order  = false;
      cfg.dlen_16bit = false;
      cfg.bus_shared = false;
      _panel.config(cfg);
    }
    setPanel(&_panel);
  }
};
