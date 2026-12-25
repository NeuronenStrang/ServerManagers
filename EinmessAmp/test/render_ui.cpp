// Zeichnet alle Bildschirmseiten am PC in PPM-Dateien (Aufruf: siehe README).
#include "../src/ui.h"
#include <cstdio>
#include <string>
using namespace dsp;
static void save(ui::Canvas& c, const std::string& p) {
  FILE* f = fopen(p.c_str(), "wb");
  fprintf(f, "P6\n%d %d\n255\n", ui::W, ui::H);
  for (int y = 0; y < ui::H; y++) for (int x = 0; x < ui::W; x++) {
    auto v = c.readPixelRGB(x, y);
    fputc(v.R8(), f); fputc(v.G8(), f); fputc(v.B8(), f);
  }
  fclose(f);
}
int main(int, char** a) {
  std::string d = std::string(a[1]) + "/";
  ui::Canvas c;
  c.setColorDepth(16);
  if (!c.createSprite(ui::W, ui::H)) return 1;
  ui::home(c, {-32, true, true, false, false, "Wohnzimmer", 0.4f, 0.25f}); save(c, d + "1.ppm");
  ui::home(c, {-30, false, false, true, false, "", 0, 0}); save(c, d + "2.ppm");
  const char* m[] = {"Einmessen", "Profile", "Klangziel: Wohnzimmer", "Mikrofon kalibrieren", "Handy / WLAN", "Anzeige drehen"};
  ui::menu(c, "Menü", m, 6, 0); save(c, d + "3.ppm");
  ui::message(c, "Linke Box, nah", "Mikrofon 30–50 cm vor die LINKE Box,\nauf Höhe des Hochtöners, Spitze zur Box.\nBitte leise sein.", "zurück", "messen"); save(c, d + "4.ppm");
  ui::progress(c, "Messung", "Linke Box\nMesston läuft …", 0.6f, false); save(c, d + "5.ppm");
  Response r; EqSet e; Curve after, t;
  for (int i = 0; i < GRID; i++) { r.level.db[i] = simulatedDb(0, gridFreq(i)); r.snr.db[i] = 60; }
  FitInfo f = fitEq(r, Target::Room, e);
  eqResponse(e, after);
  for (int i = 0; i < GRID; i++) { after.db[i] += r.level.db[i]; t.db[i] = f.refDb + targetDb(Target::Room, gridFreq(i)); }
  ui::graph(c, "Links", r.level, after, t, "verwerfen", "weiter"); save(c, d + "6.ppm");
  ui::connect(c, "Einmess-3F38", "04711234", "Mit Kamera scannen", true); save(c, d + "7.ppm");
  ui::connect(c, "Mein Heimnetz", "04711234", "http://192.168.178.42", false); save(c, d + "8.ppm");
}
