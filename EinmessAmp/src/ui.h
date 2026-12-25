// Bildschirmseiten (320 x 170). Zeichnet nur in ein Sprite, läuft daher auch am PC (test/).
#pragma once
#include <LovyanGFX.hpp>
#include "dsp.h"

namespace ui {
constexpr int W = 320, H = 170;
using Canvas = LGFX_Sprite;

struct Home {
  int volumeDb;
  bool eqOn;
  bool hasProfile;
  bool demo;
  bool micCal;
  const char* profile;
  float levelL, levelR;   // 0..1
};
void home(Canvas& c, const Home& h);
void menu(Canvas& c, const char* title, const char* const* items, int count, int selected);
// text: Zeilen mit \n getrennt (max. 5). left/right: Beschriftung für BOOT/KEY, darf nullptr sein.
void message(Canvas& c, const char* title, const char* text, const char* left, const char* right,
             bool warning = false);
void progress(Canvas& c, const char* title, const char* text, float fraction, bool demo);
void graph(Canvas& c, const char* title, const dsp::Curve& before, const dsp::Curve& after,
           const dsp::Curve& target, const char* left, const char* right);
void connect(Canvas& c, const char* ssid, const char* code, const char* status, bool ownWifi);
}  // namespace ui
