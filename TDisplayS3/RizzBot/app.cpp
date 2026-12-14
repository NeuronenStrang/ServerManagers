// Rizz Bot: Hardware-Teil (Display, Tasten, Akku)
//
// Tasten:
//   rechts (KEY/GPIO14)  kurz: neuer Spruch      lang: Display aus/an
//   links  (BOOT/GPIO0)  kurz: naechste Kategorie lang: Helligkeit

#include <Arduino.h>
#include <esp_random.h>
#include "board.h"
#include "rizz_ui.h"

#ifndef SCREEN_ROTATION
  #define SCREEN_ROTATION 1   // 3 = um 180 Grad gedreht
#endif

static LGFX_TDisplayS3 lcd;
static LGFX_Sprite spr(&lcd);
static rizz::State st;

static bool screenOff = false;
static uint8_t brightnessIdx = 0;
static const uint8_t BRIGHTNESS[] = {255, 120, 40};

struct Button {
  uint8_t pin;
  bool last = false;
  bool longFired = false;
  uint32_t downAt = 0;
};
static Button btnLeft{PIN_BUTTON_1}, btnRight{PIN_BUTTON_2};

// 0 = nichts, 1 = kurz, 2 = lang
static int readButton(Button& b) {
  bool down = digitalRead(b.pin) == LOW;
  uint32_t now = millis();
  int ev = 0;
  if (down && !b.last) { b.downAt = now; b.longFired = false; }
  if (down && !b.longFired && now - b.downAt > 700) { b.longFired = true; ev = 2; }
  if (!down && b.last && !b.longFired && now - b.downAt > 30) ev = 1;
  b.last = down;
  return ev;
}

// Akku in Prozent, -1 = am USB
static int batteryPercent() {
  static float mv = 0;
  float now = analogReadMilliVolts(PIN_BAT_VOLT) * 2.0f;
  mv = mv == 0 ? now : mv * 0.95f + now * 0.05f;
  if (mv > 4500) return -1;
  return constrain((int)((mv - 3300.0f) / 9.0f), 0, 100);
}

void setup() {
  pinMode(PIN_POWER_ON, OUTPUT);
  digitalWrite(PIN_POWER_ON, HIGH);
  pinMode(PIN_BUTTON_1, INPUT_PULLUP);
  pinMode(PIN_BUTTON_2, INPUT_PULLUP);

  lcd.init();
  lcd.setRotation(SCREEN_ROTATION);
  lcd.setBrightness(BRIGHTNESS[brightnessIdx]);

  spr.setColorDepth(16);
  spr.setPsram(true);
  if (!spr.createSprite(lcd.width(), lcd.height())) {
    spr.setPsram(false);
    spr.createSprite(lcd.width(), lcd.height());
  }
}

void loop() {
  static uint32_t lastFrame = 0;
  uint32_t now = millis();

  int l = readButton(btnLeft), r = readButton(btnRight);
  if (r == 1) {
    if (screenOff) { screenOff = false; lcd.setBrightness(BRIGHTNESS[brightnessIdx]); }
    rizz::newLine(st, now, esp_random());
  }
  if (r == 2) {
    screenOff = !screenOff;
    lcd.setBrightness(screenOff ? 0 : BRIGHTNESS[brightnessIdx]);
  }
  if (l == 1) {
    rizz::nextCategory(st);
    rizz::newLine(st, now, esp_random());
  }
  if (l == 2) {
    brightnessIdx = (brightnessIdx + 1) % sizeof(BRIGHTNESS);
    if (!screenOff) lcd.setBrightness(BRIGHTNESS[brightnessIdx]);
  }

  if (screenOff) { delay(20); return; }
  if (now - lastFrame < 30) { delay(1); return; }
  lastFrame = now;

  rizz::update(st, now);
  rizz::draw(spr, st, now, batteryPercent());
  spr.pushSprite(0, 0);
}
