#include "audio.h"
#include <Arduino.h>
#include <atomic>
#include <cmath>
#include <algorithm>
#include <driver/i2s_std.h>
#include "config.h"

namespace audio {
namespace {
constexpr int BLOCK = 240, FILTERS = dsp::TONE_FILTERS + dsp::MAX_FILTERS;
i2s_chan_handle_t tx, rx;
Es8388 codec;
bool present = false;

struct Chain {
  dsp::Biquad eq[2][FILTERS];   // zuerst die Klangregler, dann die Korrektur
  int count[2] = {0, 0};
  float gain[2] = {0, 0};
};
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
Chain wanted;
float eqTrim[2] = {1, 1}, volume = 0;
bool dirty = true;
std::atomic<float> peak[2][2];

// Messauftrag: wird vollständig gefüllt, bevor `job` gesetzt wird
struct Job {
  const float* play; int nPlay; float amp; int channel;
  float* cap; int nCap;
};
Job jobData;
std::atomic<bool> musicOff{false}, job{false}, cancel{false}, failed{false};
std::atomic<int> jobPos{0};

int32_t toI2s(float x) {
  x = std::min(std::max(x, -1.0f), 0.9999999f);
  return (int32_t)(x * 2147483520.0f) & ~0xFF;
}

void task(void*) {
  static int32_t io[BLOCK * 2];
  static Chain chain;
  dsp::BiquadState st[2][FILTERS];
  float gain[2] = {0, 0};
  int pos = 0;
  for (;;) {
    size_t n = 0;
    bool ok = i2s_channel_read(rx, io, sizeof io, &n, 200) == ESP_OK && n == sizeof io;
    if (!ok) memset(io, 0, sizeof io);
    if (job) {
      if (!ok) { failed = true; job = false; }
      const Job& j = jobData;
      for (int i = 0; i < BLOCK; i++) {
        if (job && pos + i < j.nCap) j.cap[pos + i] = io[2 * i] / 2147483648.0f;   // linker Eingang
        float v = (job && !cancel && pos + i < j.nPlay) ? j.play[pos + i] * j.amp : 0;
        io[2 * i] = j.channel == 0 ? toI2s(v) : 0;
        io[2 * i + 1] = j.channel == 1 ? toI2s(v) : 0;
      }
      pos += BLOCK;
      jobPos = pos;
      if (pos >= j.nCap || cancel) job = false;
      gain[0] = gain[1] = 0;
    } else if (musicOff) {
      memset(io, 0, sizeof io);
      pos = 0;
      gain[0] = gain[1] = 0;
    } else {
      pos = 0;
      taskENTER_CRITICAL(&lock);
      if (dirty) { chain = wanted; dirty = false; }
      taskEXIT_CRITICAL(&lock);
      for (int ch = 0; ch < 2; ch++) {
        float step = (chain.gain[ch] - gain[ch]) / BLOCK, pk = 0;   // knackfreie Pegeländerung
        for (int i = 0; i < BLOCK; i++) {
          float x = io[2 * i + ch] / 2147483648.0f;
          pk = std::max(pk, fabsf(x));
          gain[ch] += step;
          x *= gain[ch];   // vor den Filtern absenken: keine Übersteuerung durch Anhebungen
          for (int k = 0; k < chain.count[ch]; k++) x = dsp::process(chain.eq[ch][k], st[ch][k], x);
          io[2 * i + ch] = toI2s(x);
        }
        // Ungültige Zustände dürfen nie auf den Lautsprechern stehen bleiben
        for (auto& s : st[ch]) if (!std::isfinite(s.z1) || !std::isfinite(s.z2)) s = {};
        for (auto& reader : peak) if (pk > reader[ch]) reader[ch] = pk;
      }
    }
    i2s_channel_write(tx, io, sizeof io, &n, 200);
  }
}

void updateGain() {
  for (int c = 0; c < 2; c++) wanted.gain[c] = volume * eqTrim[c];
  dirty = true;
}
}  // namespace

bool begin() {
  i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  cc.dma_desc_num = 6;
  cc.dma_frame_num = BLOCK;
  cc.auto_clear = true;    // bei Aussetzern Stille statt Wiederholung
  if (i2s_new_channel(&cc, &tx, &rx) != ESP_OK) return false;
  i2s_std_config_t sc = {};
  sc.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(48000);
  sc.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
  sc.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
  sc.gpio_cfg.mclk = (gpio_num_t)PIN_I2S_MCLK;
  sc.gpio_cfg.bclk = (gpio_num_t)PIN_I2S_BCLK;
  sc.gpio_cfg.ws = (gpio_num_t)PIN_I2S_LRCK;
  sc.gpio_cfg.dout = (gpio_num_t)PIN_I2S_DOUT;
  sc.gpio_cfg.din = (gpio_num_t)PIN_I2S_DIN;
  if (i2s_channel_init_std_mode(tx, &sc) != ESP_OK || i2s_channel_init_std_mode(rx, &sc) != ESP_OK ||
      i2s_channel_enable(tx) != ESP_OK || i2s_channel_enable(rx) != ESP_OK) return false;
  delay(20);                       // der Codec braucht den Takt schon beim Einrichten
  if (!codec.begin()) {
    i2s_channel_disable(tx);
    i2s_channel_disable(rx);
    return false;
  }
  if (xTaskCreatePinnedToCore(task, "audio", 6144, nullptr, 20, nullptr, 1) != pdPASS) return false;
  delay(100);
  codec.mute(false);
  present = true;
  return true;
}

void setVolume(float db) {
  taskENTER_CRITICAL(&lock);
  volume = powf(10, db / 20);
  updateGain();
  taskEXIT_CRITICAL(&lock);
}

void setSound(const dsp::EqSet* l, const dsp::EqSet* r, const dsp::Tone& tone, float lowHz) {
  Chain c;
  dsp::Curve tc;
  dsp::toneResponse(tone, lowHz, tc);
  const float reserve = powf(10, dsp::toneHeadroom(l, r, tc) / 20);
  dsp::Biquad tf[dsp::TONE_FILTERS];
  dsp::toneFilters(tone, lowHz, tf);
  const dsp::EqSet* e[2] = {l, r};
  float trim[2];
  for (int ch = 0; ch < 2; ch++) {
    int n = e[ch] ? e[ch]->count : 0;
    c.count[ch] = dsp::TONE_FILTERS + n;
    trim[ch] = reserve * (e[ch] ? powf(10, e[ch]->trimDb / 20) : 1);
    std::copy(tf, tf + dsp::TONE_FILTERS, c.eq[ch]);
    for (int k = 0; k < n; k++)
      c.eq[ch][dsp::TONE_FILTERS + k] = dsp::peaking(e[ch]->filter[k].f, e[ch]->filter[k].gain, e[ch]->filter[k].q);
  }
  taskENTER_CRITICAL(&lock);
  wanted = c;
  eqTrim[0] = trim[0];
  eqTrim[1] = trim[1];
  updateGain();
  taskEXIT_CRITICAL(&lock);
}

void levels(float& l, float& r, int reader) { l = peak[reader][0].exchange(0); r = peak[reader][1].exchange(0); }
void mute(bool on) { if (present) codec.mute(on); }

Result playRecord(const float* play, int nPlay, float amp, int channel, Input input, float* cap,
                  int nCap, const std::function<bool(float)>& onProgress) {
  if (!present) return Result::DeviceError;
  musicOff = true;
  if (!codec.setInput(input)) return Result::DeviceError;
  for (int i = 0; i < 30; i++) {   // Eingang einschwingen lassen
    delay(10);
    if (!onProgress(0)) return Result::Aborted;
  }
  jobData = {play, nPlay, amp, channel, cap, nCap};
  cancel = failed = false;
  jobPos = 0;
  job = true;
  while (job) {
    if (!cancel && !onProgress((float)jobPos / nCap)) cancel = true;
    delay(10);
  }
  if (cancel) return Result::Aborted;
  return failed ? Result::DeviceError : Result::Ok;
}

void endMeasurement() {
  if (!present) return;
  codec.setInput(Input::Aux);
  delay(100);
  musicOff = false;
}
}  // namespace audio
