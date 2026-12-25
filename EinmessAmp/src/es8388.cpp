#include "es8388.h"
#include <Arduino.h>
#include <Wire.h>
#include "config.h"

bool Es8388::write(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(addr_);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

bool Es8388::begin() {
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 100000);
  Wire.setTimeOut(50);
  for (uint8_t a : {0x10, 0x11}) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) { addr_ = a; break; }
  }
  if (!addr_) return false;

  // Reihenfolge und Werte nach dem Espressif-Referenztreiber (esp-adf), Wortbreite 24 statt 16 Bit
  static const uint8_t init[][2] = {
      {0x19, 0x04},                              // DAC stumm
      {0x01, 0x50}, {0x02, 0x00},                // Versorgung ein
      {0x35, 0xA0}, {0x37, 0xD0}, {0x39, 0xD0},  // interne DLL aus
      {0x08, 0x00},                              // Slave
      {0x04, 0xC0},                              // Ausgänge vorerst aus
      {0x00, 0x12},                              // Aufnahme und Wiedergabe gleichzeitig
      {0x17, 0x00}, {0x18, 0x02},                // DAC: I2S 24 Bit, 256 fs
      {0x1A, 0x00}, {0x1B, 0x00},                // DAC digital 0 dB
      {0x26, 0x00}, {0x27, 0x90}, {0x2A, 0x90},  // nur DAC auf die Mischer
      {0x2B, 0x80}, {0x2D, 0x00},                // gemeinsamer LRCK
      {0x2E, 0x1E}, {0x2F, 0x1E}, {0x30, 0x1E}, {0x31, 0x1E},  // Ausgänge 0 dB
      {0x03, 0xFF},                              // ADC aus während der Einstellung
      {0x0B, 0x02}, {0x0C, 0x00}, {0x0D, 0x02},  // ADC: I2S 24 Bit, 256 fs
      {0x10, 0x00}, {0x11, 0x00},                // ADC digital 0 dB
      {0x12, 0x38},                              // automatische Aussteuerung (ALC) aus
      {0x02, 0xF0}, {0x02, 0x00},                // Ablaufsteuerung neu starten
      {0x03, 0x00}, {0x04, 0x3C},                // ADC und alle Ausgänge ein
  };
  for (auto& r : init)
    if (!write(r[0], r[1])) return false;
  return setInput(Input::Aux);
}

bool Es8388::setInput(Input in) {
  uint8_t pga = (in == Input::Mic ? MIC_PGA_DB : AUX_PGA_DB) / 3;
  return write(0x09, pga << 4 | pga) && write(0x0A, in == Input::Mic ? 0x00 : 0x50);
}
bool Es8388::mute(bool on) { return write(0x19, on ? 0x04 : 0x00); }
