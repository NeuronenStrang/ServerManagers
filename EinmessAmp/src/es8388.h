#pragma once
#include <cstdint>

enum class Input { Mic, Aux };

// Audiocodec ES8388 als I2S-Slave: 48 kHz, 24 Bit, MCLK = 256 x fs.
class Es8388 {
 public:
  bool begin();               // false: kein Codec gefunden oder er antwortet nicht
  bool setInput(Input in);
  bool mute(bool on);
 private:
  uint8_t addr_ = 0;
  bool write(uint8_t reg, uint8_t value);
};
