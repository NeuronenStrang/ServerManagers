// PC-Test des Messkerns:  g++ -O2 -std=c++17 test/test_dsp.cpp src/dsp.cpp -o /tmp/t && /tmp/t
#include "../src/dsp.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using namespace dsp;
static int fails = 0;
#define CHECK(c, ...) do { bool ok = (c); printf("%s  ", ok ? "ok    " : "FEHLER"); printf(__VA_ARGS__); puts(""); fails += !ok; } while (0)

static float spread(const Curve& c, float f1, float f2) {   // RMS-Abweichung vom Mittel
  float m = meanDb(c, f1, f2), s = 0; int n = 0;
  for (int i = gridIndex(f1); i <= gridIndex(f2); i++, n++) s += (c.db[i] - m) * (c.db[i] - m);
  return sqrtf(s / n);
}

int main() {
  std::vector<Complex> buf(FFT_N), tw(FFT_N / 2);
  Workspace w{buf.data(), tw.data()};
  initWorkspace(w);
  std::vector<float> sweep(SWEEP_N), cap(CAPTURE_N);
  makeSweep(sweep.data(), SWEEP_N, 15, 22000);

  // 1. FFT: einzelner Ton landet im richtigen Bin
  for (int i = 0; i < 4096; i++) buf[i] = {cosf(2 * M_PI * 100 * i / 4096), 0};
  fft(w, buf.data(), 4096);
  CHECK(fabsf(buf[100].re - 2048) < 1 && fabsf(buf[101].re) < 1, "FFT");

  // 2. Messung gegen den bekannten Frequenzgang
  Response r;
  for (int v = 0; v < 2; v++) {
    simulate(sweep.data(), 0.1f, cap.data(), v, 1e-5f);
    CHECK(analyse(w, sweep.data(), cap.data(), 0.1f, 400, r), "Auswertung laeuft (Kanal %d)", v);
    float worst = 0, at = 0;
    for (int i = gridIndex(40); i <= gridIndex(16000); i++) {
      float e = fabsf(r.level.db[i] - simulatedDb(v, gridFreq(i)));
      if (e > worst) worst = e, at = gridFreq(i);
    }
    CHECK(worst < 0.7f, "Messfehler max. %.2f dB (bei %.0f Hz)", worst, at);
  }
  // 3. Amplitudenunabhängig
  Response r2;
  simulate(sweep.data(), 0.02f, cap.data(), 1, 1e-6f);
  analyse(w, sweep.data(), cap.data(), 0.02f, 400, r2);
  CHECK(fabsf(meanDb(r.level, 300, 3000) - meanDb(r2.level, 300, 3000)) < 0.1f, "Pegel unabhaengig von der Lautstaerke");

  // 4. Equalizer: Vorhersage und echte Nachmessung mit den Biquads
  for (int v = 0; v < 5; v++) for (int t = 0; t < 3; t++) {
    simulate(sweep.data(), 0.1f, cap.data(), v, 1e-5f);
    analyse(w, sweep.data(), cap.data(), 0.1f, 400, r);
    EqSet eq;
    FitInfo fi = fitEq(r, (Target)t, eq);
    BiquadState st[MAX_FILTERS];
    Biquad bq[MAX_FILTERS];
    for (int k = 0; k < eq.count; k++) bq[k] = peaking(eq.filter[k].f, eq.filter[k].gain, eq.filter[k].q);
    for (float& x : cap) for (int k = 0; k < eq.count; k++) x = process(bq[k], st[k], x);
    Response after;
    analyse(w, sweep.data(), cap.data(), 0.1f, 400, after);
    Curve b = r.level, a = after.level;
    for (int i = 0; i < GRID; i++) { float g = targetDb((Target)t, gridFreq(i)); b.db[i] -= g; a.db[i] -= g; }
    float sb = spread(b, 80, 15000), sa = spread(a, 80, 15000);
    Curve e; eqResponse(eq, e);
    float mx = -99, sub = -99;
    for (int i = 0; i < GRID; i++) { mx = fmaxf(mx, e.db[i]); if (gridFreq(i) < 35) sub = fmaxf(sub, e.db[i]); }
    CHECK(sa < 1.0f && sa < sb, "Raum %d Ziel %d: Welligkeit %.2f -> %.2f dB, %d Filter, ab %.0f Hz", v, t, sb, sa, (int)eq.count, fi.lowHz);
    CHECK(mx < 5.0f && sub < 1.5f, "  Anhebung max. %.1f dB, unter 35 Hz %.1f dB, Reserve %.1f", mx, sub, eq.trimDb);
    CHECK(eq.trimDb <= -mx + 0.01f, "  genug Uebersteuerungsreserve");
  }

  // 5. Schmales Raumloch wird nicht zugeschüttet
  simulate(sweep.data(), 0.1f, cap.data(), 0, 1e-5f);
  analyse(w, sweep.data(), cap.data(), 0.1f, 400, r);
  EqSet e0, e1; fitEq(r, Target::Neutral, e0);
  Biquad notch = peaking(500, -20, 20);
  for (int i = 0; i < GRID; i++) r.level.db[i] += responseDb(notch, gridFreq(i));
  fitEq(r, Target::Neutral, e1);
  Curve c0, c1; eqResponse(e0, c0); eqResponse(e1, c1);
  CHECK(c1.db[gridIndex(500)] - c0.db[gridIndex(500)] < 2.5f, "Raumloch 500 Hz: nur %.1f dB mehr Anhebung", c1.db[gridIndex(500)] - c0.db[gridIndex(500)]);

  // 6. Reines Rauschen (Mikrofon ab) wird als unbrauchbar erkannt
  std::vector<float> zero(SWEEP_N, 0.f);
  simulate(zero.data(), 0, cap.data(), 0, 1e-3f);
  analyse(w, sweep.data(), cap.data(), 0.1f, 400, r2);
  CHECK(meanDb(r2.snr, 300, 3000) < 12, "Kein Mikrofonsignal: Rauschabstand %.1f dB", meanDb(r2.snr, 300, 3000));

  for (float n : {1e-4f, 1e-3f, 1e-2f}) {
    simulate(sweep.data(), 0.1f, cap.data(), 0, n);
    analyse(w, sweep.data(), cap.data(), 0.1f, 400, r2);
    float worst = 0;
    for (int i = gridIndex(40); i <= gridIndex(16000); i++)
      if (r2.snr.db[i] >= 12) worst = fmaxf(worst, fabsf(r2.level.db[i] - simulatedDb(0, gridFreq(i))));
    CHECK(worst < 2.5f, "Rauschen %.0e: Rauschabstand %.0f dB, Fehler im gueltigen Bereich %.2f dB", n, meanDb(r2.snr, 300, 3000), worst);
  }

  // 7. Kalibrierdateien
  auto parse = [](std::string s, Curve& c) { return parseCurve(s.data(), s.size(), c); };
  Curve c;
  CHECK(parse("* Kopf\n\"Sens Factor =-1.2dB\"\n20.0\t-1.0\n100\t0.0\r\n1000 0\n5000 1.5 12.0\n20000 -3", c) == 5 && fabsf(c.db[0] + 1) < .01f && fabsf(c.db[GRID - 1] + 3) < .05f, "Format Tab/Leerzeichen/CRLF");
  CHECK(parse("20,-1\n100,0.5\n1000,0\n5000,1\n20000,2\n", c) == 5 && fabsf(c.db[gridIndex(100)] - .5f) < .05f, "Format CSV mit Komma");
  CHECK(parse("20;-1\n100;0\n1000;0\n5000;1\n20000;2\n", c) == 5, "Format Semikolon");
  CHECK(parse("20,5;-1,5\n100,0;0,5\n1000,0;0\n5000;1\n20000;2\n", c) == 5 && fabsf(c.db[0] + 1.5f) < .01f, "Dezimalkomma");
  CHECK(parse("20, -1\n100, 5\n1000, 0\n5000, 1\n20000, 2\n", c) == 5 && fabsf(c.db[gridIndex(100)] - 5) < .1f, "Komma und Leerzeichen");
  CHECK(parse("hallo\nwelt", c) == 0 && parse("", c) == 0 && parse("100 1\n50 1\n20 1\n10 1\n5 1", c) == 0, "Unsinn wird abgelehnt");

  // 8. Mikrofonabgleich: künstlichen Mikrofonfehler wiederfinden
  simulate(sweep.data(), 0.1f, cap.data(), 0, 1e-6f);
  analyse(w, sweep.data(), cap.data(), 0.1f, 200, r);
  Biquad err = peaking(9000, 5, 1);
  BiquadState es;
  for (float& x : cap) x = 0.5f * process(err, es, x);
  Response mic;
  analyse(w, sweep.data(), cap.data(), 0.1f, 200, mic);
  Curve cal;
  CHECK(deriveMicCal(mic, r.level, &r.snr, cal), "Mikrofonabgleich laeuft");
  float worst = 0;
  for (int i = gridIndex(50); i <= gridIndex(16000); i++) worst = fmaxf(worst, fabsf(cal.db[i] - responseDb(err, gridFreq(i)) + responseDb(err, 1000)));
  CHECK(worst < 0.5f, "Mikrofonfehler auf %.2f dB genau gefunden", worst);

  // 9. Balance
  Response L, R; EqSet el, er;
  simulate(sweep.data(), 0.1f, cap.data(), 0, 1e-5f); analyse(w, sweep.data(), cap.data(), 0.1f, 400, L);
  simulate(sweep.data(), 0.1f, cap.data(), 1, 1e-5f); analyse(w, sweep.data(), cap.data(), 0.1f, 400, R);
  fitEq(L, Target::Neutral, el); fitEq(R, Target::Neutral, er);
  float tl = el.trimDb, tr = er.trimDb;
  applyBalance(el, er, L, R);
  Curve a, b; eqResponse(el, a); eqResponse(er, b);
  float d = meanDb(L.level, 300, 3000) + meanDb(a, 300, 3000) + el.trimDb - meanDb(R.level, 300, 3000) - meanDb(b, 300, 3000) - er.trimDb;
  CHECK(fabsf(d) < 0.1f && el.trimDb <= tl && er.trimDb <= tr, "Balance links/rechts: Rest %.2f dB", d);

  // 10. Klangregler
  auto at = [&](const Curve& c, float f) { return c.db[gridIndex(f)]; };
  toneResponse({6, 0, 0}, 50, c);
  CHECK(at(c, 80) > 3 && at(c, 20) < 1.5f && fabsf(at(c, 1000)) < 0.3f, "Bass +6: 80 Hz %.1f, 20 Hz %.1f, 1 kHz %.1f dB", at(c, 80), at(c, 20), at(c, 1000));
  toneResponse({-6, 0, 0}, 50, c);
  CHECK(at(c, 25) < -5, "Bass -6: 25 Hz %.1f dB", at(c, 25));
  toneResponse({0, 0, 6}, 50, c);
  CHECK(fabsf(at(c, 18000) - 6) < 0.6f && fabsf(at(c, 200)) < 0.2f, "Hoehen +6: 18 kHz %.1f, 200 Hz %.1f dB", at(c, 18000), at(c, 200));
  toneResponse({0, -4, 0}, 50, c);
  CHECK(fabsf(at(c, 1000) + 4) < 0.1f, "Mitten -4: 1 kHz %.1f dB", at(c, 1000));
  toneResponse({0, 0, 0}, 50, c);
  CHECK(fabsf(at(c, 20)) < 0.01f && fabsf(at(c, 15000)) < 0.01f && toneHeadroom(&el, &er, c) > -0.01f, "Regler auf 0 aendern nichts");
  bool safe = true;
  for (float bs : {-6.f, 0.f, 6.f}) for (float m : {-6.f, 0.f, 6.f}) for (float t : {-6.f, 0.f, 6.f}) {
    toneResponse({bs, m, t}, 45, c);
    float h = toneHeadroom(&el, &er, c);
    eqResponse(el, a); eqResponse(er, b);
    for (int i = 0; i < GRID; i++) safe &= a.db[i] + c.db[i] + el.trimDb + h < 0.01f && b.db[i] + c.db[i] + er.trimDb + h < 0.01f;
  }
  CHECK(safe, "Keine Uebersteuerung bei allen Reglerstellungen");

  printf("\n%s\n", fails ? "FEHLGESCHLAGEN" : "Alle Tests bestanden");
  return fails != 0;
}
