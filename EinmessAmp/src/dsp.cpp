#include "dsp.h"
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <algorithm>

namespace dsp {
namespace {
constexpr double PI_D = 3.14159265358979323846;
constexpr float PI_F = 3.14159265f;
constexpr int SPEC_N = 32768;         // FFT-Länge für die gefensterte Impulsantwort
constexpr float SNR_MIN_DB = 12.0f;
constexpr float MAX_BOOST_DB = 4.0f;
constexpr float MAX_CUT_DB = -12.0f;

float toDb(float power) { return 10.0f * log10f(power + 1e-20f); }
float fromDb(float db) { return powf(10.0f, db * 0.1f); }

// Vorberechnete Stützstellen, damit die Filteranpassung schnell bleibt.
struct GridTrig {
  float c1[GRID], c2[GRID];
  GridTrig() {
    for (int i = 0; i < GRID; i++) {
      float w = 2 * PI_F * gridFreq(i) / FS;
      // 1-cos(w) statt cos(w): bei tiefen Frequenzen sonst Auslöschung in float
      float s = sinf(w * 0.5f);
      c1[i] = 4 * s * s;            // phi*4 mit phi = sin^2(w/2)
      c2[i] = c1[i] * c1[i];
    }
  }
};
const GridTrig& gridTrig() { static GridTrig t; return t; }

float magPower(const Biquad& b, float p, float pp) {
  // |H|^2 über phi = sin^2(w/2); numerisch stabil bei tiefen Frequenzen
  float sb = b.b0 + b.b1 + b.b2, sa = 1 + b.a1 + b.a2;
  float n = sb * sb - p * (b.b0 * b.b1 + 4 * b.b0 * b.b2 + b.b1 * b.b2) + pp * b.b0 * b.b2;
  float d = sa * sa - p * (b.a1 + 4 * b.a2 + b.a1 * b.a2) + pp * b.a2;
  return std::max(n, 1e-20f) / std::max(d, 1e-20f);
}

void peqCurve(const Peq& f, Curve& out) {
  // Analoger Prototyp mit Bilinear-Verzerrung: exakt und ohne Rundungsprobleme
  const GridTrig& g = gridTrig();
  float A = powf(10.0f, f.gain / 40.0f);
  float s0 = sinf(PI_F * f.f / FS), t0 = s0 * s0 / (1 - s0 * s0);   // tan^2(w0/2)
  for (int i = 0; i < GRID; i++) {
    float phi = g.c1[i] * 0.25f, x = phi / (1 - phi) / t0;          // (W/W0)^2
    float k = (1 - x) * (1 - x), m = x / (f.q * f.q);
    out.db[i] = 10.0f * log10f((k + m * A * A) / (k + m / (A * A)));
  }
}
}  // namespace

float gridFreq(int i) { return 20.0f * powf(1000.0f, (float)i / (GRID - 1)); }
int gridIndex(float f) {
  int i = (int)lroundf(logf(f / 20.0f) / logf(1000.0f) * (GRID - 1));
  return std::min(std::max(i, 0), GRID - 1);
}

void smooth(const Curve& in, Curve& out, float octaves) {
  static const float perOct = (GRID - 1) / log2f(1000.0f);
  int h = std::max(0, (int)lroundf(octaves * perOct * 0.5f));
  Curve tmp;
  for (int i = 0; i < GRID; i++) {
    int a = std::max(0, i - h), b = std::min(GRID - 1, i + h);
    float s = 0;
    for (int k = a; k <= b; k++) s += fromDb(in.db[k]);
    tmp.db[i] = toDb(s / (b - a + 1));
  }
  out = tmp;
}

float meanDb(const Curve& c, float f1, float f2) {
  int a = gridIndex(f1), b = gridIndex(f2);
  float s = 0;
  for (int i = a; i <= b; i++) s += c.db[i];
  return s / (b - a + 1);
}

// ---------------------------------------------------------------- Filter
Biquad peaking(float f, float gainDb, float q) {
  double A = pow(10.0, gainDb / 40.0), w = 2 * PI_D * f / FS, al = sin(w) / (2 * q), c = cos(w);
  double a0 = 1 + al / A;
  Biquad b;
  b.b0 = (1 + al * A) / a0; b.b1 = -2 * c / a0; b.b2 = (1 - al * A) / a0;
  b.a1 = -2 * c / a0; b.a2 = (1 - al / A) / a0;
  return b;
}
Biquad lowpass(float f, float q) {
  double w = 2 * PI_D * f / FS, al = sin(w) / (2 * q), c = cos(w), a0 = 1 + al;
  Biquad b;
  b.b0 = b.b2 = (1 - c) / 2 / a0; b.b1 = (1 - c) / a0; b.a1 = -2 * c / a0; b.a2 = (1 - al) / a0;
  return b;
}
Biquad highpass(float f, float q) {
  double w = 2 * PI_D * f / FS, al = sin(w) / (2 * q), c = cos(w), a0 = 1 + al;
  Biquad b;
  b.b0 = b.b2 = (1 + c) / 2 / a0; b.b1 = -(1 + c) / a0; b.a1 = -2 * c / a0; b.a2 = (1 - al) / a0;
  return b;
}
Biquad shelf(float f, float gainDb, bool high) {
  double A = pow(10.0, gainDb / 40.0), w = 2 * PI_D * f / FS, c = cos(w);
  double k = 2 * sqrt(A) * sin(w) / 2 * sqrt(2.0);      // Flankensteilheit 1
  double s = high ? -1 : 1;
  double a0 = (A + 1) + s * (A - 1) * c + k;
  Biquad b;
  b.b0 = A * ((A + 1) - s * (A - 1) * c + k) / a0;
  b.b1 = s * 2 * A * ((A - 1) - s * (A + 1) * c) / a0;
  b.b2 = A * ((A + 1) - s * (A - 1) * c - k) / a0;
  b.a1 = -s * 2 * ((A - 1) + s * (A + 1) * c) / a0;
  b.a2 = ((A + 1) + s * (A - 1) * c - k) / a0;
  return b;
}

void toneFilters(const Tone& t, float lowHz, Biquad (&out)[TONE_FILTERS]) {
  float low = std::min(std::max(lowHz, 25.0f), 90.0f);
  out[0] = shelf(140, t.bass, false);
  // Gegenläufiges Shelf: nimmt eine Bassanhebung unterhalb der Box-Grenze wieder zurück
  out[1] = shelf(low * 0.7f, t.bass > 0 ? -t.bass : 0, false);
  out[2] = peaking(1000, t.mid, 0.6f);
  out[3] = shelf(5000, t.treble, true);
}

void toneResponse(const Tone& t, float lowHz, Curve& out) {
  Biquad b[TONE_FILTERS];
  toneFilters(t, lowHz, b);
  for (int i = 0; i < GRID; i++) {
    out.db[i] = 0;
    for (auto& q : b) out.db[i] += responseDb(q, gridFreq(i));
  }
}

float toneHeadroom(const EqSet* l, const EqSet* r, const Curve& tone) {
  float extra = 0;
  for (const EqSet* e : {l, r}) {
    Curve c;
    memset(&c, 0, sizeof c);
    if (e) eqResponse(*e, c);
    float before = 0, after = 0;     // vor den Reglern reservierte / jetzt nötige Reserve
    for (int i = 0; i < GRID; i++) {
      before = std::max(before, c.db[i]);
      after = std::max(after, c.db[i] + tone.db[i]);
    }
    extra = std::max(extra, after - before);
  }
  return -extra;
}

float responseDb(const Biquad& b, float f) {
  float s = sinf(PI_F * f / FS), p = 4 * s * s;
  return 10.0f * log10f(magPower(b, p, p * p));
}
void eqResponse(const EqSet& e, Curve& out) {
  memset(&out, 0, sizeof out);
  Curve c;
  for (int k = 0; k < e.count; k++) {
    peqCurve(e.filter[k], c);
    for (int i = 0; i < GRID; i++) out.db[i] += c.db[i];
  }
}

// ---------------------------------------------------------------- Messung
void makeSweep(float* out, int n, float f1, float f2) {
  double k = exp(log((double)f2 / f1) / n), dphi = 2 * PI_D * f1 / FS, phi = 0;
  int fadeIn = n / 32, fadeOut = n / 256;
  for (int i = 0; i < n; i++) {
    float g = 1;
    if (i < fadeIn) g = 0.5f - 0.5f * cosf(PI_F * i / fadeIn);
    if (i >= n - fadeOut) g *= 0.5f - 0.5f * cosf(PI_F * (n - 1 - i) / fadeOut);
    out[i] = g * sinf((float)phi);
    phi += dphi;
    if (phi > 2 * PI_D) phi -= 2 * PI_D;
    dphi *= k;
  }
}

void initWorkspace(Workspace& w) {
  // Drehzeiger je Viertel; Rekursion in double wäre langsamer als sinf/cosf mit Hardware-FPU
  for (int i = 0; i < FFT_N / 2; i++) {
    float a = 2 * PI_F * ((float)i / FFT_N);
    w.twiddle[i].re = cosf(a);
    w.twiddle[i].im = -sinf(a);
  }
}

void fft(const Workspace& w, Complex* x, int n) {
  for (int i = 1, j = 0; i < n; i++) {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(x[i], x[j]);
  }
  for (int len = 2; len <= n; len <<= 1) {
    int half = len / 2, step = FFT_N / len;
    for (int s = 0; s < n; s += len) {
      const Complex* tw = w.twiddle;
      for (int a = s; a < s + half; a++, tw += step) {
        Complex& u = x[a];
        Complex& v = x[a + half];
        float re = v.re * tw->re - v.im * tw->im, im = v.re * tw->im + v.im * tw->re;
        v.re = u.re - re; v.im = u.im - im;
        u.re += re; u.im += im;
      }
    }
  }
}

// Fenstert das in fft[].re liegende IR ab `start` und liefert das Leistungsspektrum
// auf dem Frequenzraster (Arbeitsbereich: scratch, SPEC_N Werte).
static void windowedSpectrum(const Workspace& w, const float* ir, int len, int pre,
                             Complex* scratch, Curve& out) {
  for (int i = 0; i < SPEC_N; i++) {
    float v = 0;
    if (i < len) {
      float g = 1;
      int tail = len / 2;
      if (i < pre) g = 0.5f - 0.5f * cosf(PI_F * i / pre);
      else if (i >= len - tail) g = 0.5f - 0.5f * cosf(PI_F * (len - 1 - i) / tail);
      v = ir[i] * g;
    }
    scratch[i] = {v, 0};
  }
  fft(w, scratch, SPEC_N);
  const float binHz = FS / SPEC_N;
  for (int i = 0; i < GRID; i++) {
    float f = gridFreq(i);
    float oct = f < 300 ? 1.0f / 12 : 1.0f / 6;
    float lo = f * powf(2, -oct / 2) / binHz, hi = f * powf(2, oct / 2) / binHz;
    float sum = 0, weight = 0;
    // anteilige Randbins, damit tiefe Frequenzen (wenige Bins) glatt bleiben
    for (int k = (int)floorf(lo); k <= (int)ceilf(hi) && k < SPEC_N / 2; k++) {
      float cover = std::min(hi, k + 0.5f) - std::max(lo, k - 0.5f);
      if (cover <= 0) continue;
      sum += cover * (scratch[k].re * scratch[k].re + scratch[k].im * scratch[k].im);
      weight += cover;
    }
    out.db[i] = toDb(sum / weight);
  }
}

bool analyse(Workspace& w, const float* sweep, const float* capture, float amplitude,
             float windowMs, Response& out) {
  const int N = FFT_N;
  Complex* z = w.fft;
  // Zwei reelle Signale in einer komplexen FFT: Sweep = Realteil, Aufnahme = Imaginärteil
  for (int i = 0; i < N; i++) {
    z[i].re = i < SWEEP_N ? sweep[i] * amplitude : 0;
    z[i].im = i < CAPTURE_N ? capture[i] : 0;
  }
  fft(w, z, N);
  float maxP = 0;
  for (int k = 1; k < N / 2; k++) {
    float re = 0.5f * (z[k].re + z[N - k].re), im = 0.5f * (z[k].im - z[N - k].im);
    maxP = std::max(maxP, re * re + im * im);
  }
  if (maxP <= 0) return false;
  float eps = maxP * 1e-6f;
  z[0] = z[N / 2] = {0, 0};
  for (int k = 1; k < N / 2; k++) {
    Complex a = z[k], b = z[N - k];
    float xr = 0.5f * (a.re + b.re), xi = 0.5f * (a.im - b.im);
    float yr = 0.5f * (a.im + b.im), yi = -0.5f * (a.re - b.re);
    float p = xr * xr + xi * xi + eps;
    float hr = (yr * xr + yi * xi) / p, hi = (yi * xr - yr * xi) / p;
    // Rücktransformation über die Vorwärts-FFT: konjugiert eintragen
    z[k] = {hr, -hi};
    z[N - k] = {hr, hi};
  }
  fft(w, z, N);
  // Realteile dicht packen; die hintere Hälfte des Puffers wird danach frei
  float* ir = reinterpret_cast<float*>(z);
  for (int i = 0; i < N; i++) ir[i] = z[i].re / N;

  int peak = 0;
  float best = 0;
  for (int i = 0; i < 24000; i++)
    if (fabsf(ir[i]) > best) { best = fabsf(ir[i]); peak = i; }
  if (best <= 0) return false;

  int pre = (int)(0.003f * FS);
  int len = std::min(pre + (int)(windowMs * 0.001f * FS), SPEC_N);
  int start = std::max(0, peak - pre);
  Complex* scratch = z + N / 2;
  windowedSpectrum(w, ir + start, len, pre, scratch, out.level);
  // Rauschen: gleich langes Stück hinter der Impulsantwort. Es muss vor dem Ende des
  // Nachlaufs liegen: spätere Stellen enthalten für hohe Frequenzen keine Aufnahme mehr.
  Curve noise;
  windowedSpectrum(w, ir + (CAPTURE_N - SWEEP_N) - len, len, pre, scratch, noise);
  smooth(noise, noise, 0.5f);
  for (int i = 0; i < GRID; i++) out.snr.db[i] = out.level.db[i] - noise.db[i];
  return true;
}

// ---------------------------------------------------------------- Kalibrierung
int parseCurve(const char* text, size_t len, Curve& out) {
  int points = 0, gi = 0;
  float pf = 0, pd = 0;
  size_t pos = 0;
  while (pos < len) {
    char line[160];
    size_t n = 0;
    while (pos < len && text[pos] != '\n' && text[pos] != '\r') {
      if (n < sizeof line - 1) line[n++] = text[pos];
      pos++;
    }
    pos++;
    line[n] = 0;
    char* p = line;
    if ((uint8_t)p[0] == 0xEF && (uint8_t)p[1] == 0xBB && (uint8_t)p[2] == 0xBF) p += 3;
    while (*p == ' ' || *p == '\t') p++;
    if (!((*p >= '0' && *p <= '9') || *p == '.')) continue;   // Kommentar oder Kopfzeile
    // Dezimalkomma: Komma zwischen Ziffern, wenn es ein anderes Trennzeichen gibt
    bool otherSep = strpbrk(p, ";\t ") != nullptr, hasDot = strchr(p, '.') != nullptr;
    for (char* c = p; *c; c++) {
      if (*c == ';') *c = ' ';
      else if (*c == ',') {
        bool digits = c > p && c[-1] >= '0' && c[-1] <= '9' && c[1] >= '0' && c[1] <= '9';
        *c = (otherSep && !hasDot && digits) ? '.' : ' ';
      }
    }
    char *e1, *e2;
    float f = strtof(p, &e1);
    float d = strtof(e1, &e2);
    if (e1 == p || e2 == e1 || !std::isfinite(f) || !std::isfinite(d)) continue;
    if (f <= 0 || f > 200000 || fabsf(d) > 300) return 0;
    if (points && f <= pf) return 0;
    while (gi < GRID && gridFreq(gi) <= f) {
      float g = gridFreq(gi);
      out.db[gi++] = points ? pd + (d - pd) * logf(g / pf) / logf(f / pf) : d;
    }
    pf = f; pd = d;
    points++;
  }
  if (points < 5) return 0;
  while (gi < GRID) out.db[gi++] = pd;
  return points;
}

void normaliseAt1k(Curve& c) {
  float m = meanDb(c, 900, 1100);
  for (float& v : c.db) v -= m;
}
void subtract(Curve& a, const Curve& b) {
  for (int i = 0; i < GRID; i++) a.db[i] -= b.db[i];
}

bool deriveMicCal(const Response& mic, const Curve& reference, const Curve* refSnr, Curve& cal) {
  int lo = -1, hi = -1;
  int mid = gridIndex(1000);
  auto ok = [&](int i) {
    return mic.snr.db[i] >= SNR_MIN_DB && (!refSnr || refSnr->db[i] >= SNR_MIN_DB);
  };
  if (!ok(mid)) return false;
  for (lo = mid; lo > 0 && ok(lo - 1); lo--) {}
  for (hi = mid; hi < GRID - 1 && ok(hi + 1); hi++) {}
  if (gridFreq(lo) > 200 || gridFreq(hi) < 8000) return false;
  cal = mic.level;
  subtract(cal, reference);
  for (int i = 0; i < lo; i++) cal.db[i] = cal.db[lo];
  for (int i = hi + 1; i < GRID; i++) cal.db[i] = cal.db[hi];
  smooth(cal, cal, 1.0f / 3);
  normaliseAt1k(cal);
  // Mehr als +-15 dB hat kein brauchbares Mikrofon: dann stimmte die Aufstellung nicht
  for (float v : cal.db) if (fabsf(v) > 15) return false;
  return true;
}

// ---------------------------------------------------------------- Equalizer
float targetDb(Target t, float f) {
  if (t == Target::Neutral) return 0;
  float bass = t == Target::Room ? 3.0f : 5.0f, treble = t == Target::Room ? -1.5f : -3.0f;
  float x = f / 110.0f, y = f / 4000.0f;
  return bass / (1 + x * x) + treble * (y * y) / (1 + y * y);
}

void averagePower(Response& acc, const Response& add, int n) {
  for (int i = 0; i < GRID; i++) {
    if (n == 0) {
      acc.level.db[i] = add.level.db[i];
      acc.snr.db[i] = add.snr.db[i];
    } else {
      acc.level.db[i] = toDb((fromDb(acc.level.db[i]) * n + fromDb(add.level.db[i])) / (n + 1));
      acc.snr.db[i] = std::min(acc.snr.db[i], add.snr.db[i]);
    }
  }
}

void combine(const Response& nf, const Response* room, Response& out) {
  if (!room) { out = nf; return; }
  float shift = meanDb(room->level, 200, 800) - meanDb(nf.level, 200, 800);
  for (int i = 0; i < GRID; i++) {
    float t = log2f(gridFreq(i) / 200.0f);                  // 200..400 Hz überblenden
    t = std::min(std::max(t, 0.0f), 1.0f);
    out.level.db[i] = (1 - t) * room->level.db[i] + t * (nf.level.db[i] + shift);
    out.snr.db[i] = t < 0.5f ? room->snr.db[i] : nf.snr.db[i];
  }
}

FitInfo fitEq(const Response& r, Target t, EqSet& out) {
  memset(&out, 0, sizeof out);
  FitInfo info;
  Curve meas, wide, want;
  for (int i = 0; i < GRID; i++) meas.db[i] = r.level.db[i] - targetDb(t, gridFreq(i));
  smooth(meas, meas, 1.0f / 6);
  smooth(meas, wide, 1.0f);
  info.refDb = meanDb(meas, 300, 3000);

  // Nutzbarer Bereich des Lautsprechers: außerhalb wird nie angehoben
  int lo = 0, hi = GRID - 1;
  auto usable = [&](int i) {
    return meas.db[i] >= info.refDb - 10 && r.snr.db[i] >= SNR_MIN_DB;
  };
  while (lo < gridIndex(300) && !usable(lo)) lo++;
  while (hi > gridIndex(3000) && !usable(hi)) hi--;
  info.lowHz = gridFreq(lo);
  info.highHz = gridFreq(hi);

  for (int i = 0; i < GRID; i++) {
    float w = info.refDb - meas.db[i];
    // Schmale Einbrüche sind Auslöschungen: nur anheben, was auch breit gemittelt fehlt
    if (w > 0) w = std::min(w, std::max(0.0f, info.refDb - wide.db[i]));
    w = std::min(std::max(w, MAX_CUT_DB), MAX_BOOST_DB);
    if (i < lo || i > hi) w = r.snr.db[i] >= SNR_MIN_DB ? std::min(w, 0.0f) : 0.0f;
    want.db[i] = w;
  }

  Curve parts[MAX_FILTERS], total;
  memset(&total, 0, sizeof total);
  auto cost = [&](const Curve& c) {
    float s = 0;
    for (int i = 0; i < GRID; i++) {
      float d = want.db[i] - c.db[i];
      s += d * d * (d < 0 && c.db[i] > 0 ? 2.0f : 1.0f);    // zu viel Anhebung zählt doppelt
    }
    return s;
  };
  float current = cost(total);
  const float loF = std::max(20.0f, info.lowHz * 0.8f), hiF = std::min(18000.0f, info.highHz);

  for (int n = 0; n < MAX_FILTERS; n++) {
    Curve res;
    for (int i = 0; i < GRID; i++) res.db[i] = want.db[i] - total.db[i];
    // Größte Abweichung nach Fläche (1/3-Oktav-Mittel), nicht nach Einzelspitze
    int at = -1;
    float best = 0.6f;
    for (int i = 4; i < GRID - 4; i++) {
      float s = 0;
      for (int k = -4; k <= 4; k++) s += res.db[i + k];
      if (fabsf(s / 9) > best) { best = fabsf(s / 9); at = i; }
    }
    if (at < 0) break;
    float g = res.db[at];
    int a = at, b = at;
    while (a > 0 && res.db[a] * g > 0 && fabsf(res.db[a]) > fabsf(g) / 2) a--;
    while (b < GRID - 1 && res.db[b] * g > 0 && fabsf(res.db[b]) > fabsf(g) / 2) b++;
    float bw = std::max(gridFreq(b) / gridFreq(a), 1.05f);
    auto clampFilter = [&](Peq& p) {
      p.f = std::min(std::max(p.f, loF), hiF);
      p.gain = std::min(std::max(p.gain, MAX_CUT_DB), MAX_BOOST_DB);
      p.q = std::min(std::max(p.q, 0.4f), p.gain > 0 ? 2.0f : 8.0f);
    };
    out.filter[n] = {gridFreq(at), g, sqrtf(bw) / (bw - 1)};
    clampFilter(out.filter[n]);
    peqCurve(out.filter[n], parts[n]);
    for (int i = 0; i < GRID; i++) total.db[i] += parts[n].db[i];
    out.count = n + 1;
    current = cost(total);

    // Alle bisherigen Filter gemeinsam nachziehen
    for (float step = 1.0f; step > 0.2f; step *= 0.5f) {
      for (int pass = 0; pass < 2; pass++)
        for (int k = 0; k <= n; k++)
          for (int m = 0; m < 6; m++) {
            Peq p = out.filter[k];
            float s = (m & 1) ? -step : step;
            if (m < 2) p.f *= powf(2, s / 8);
            else if (m < 4) p.gain += s;
            else p.q *= powf(2, s / 2);
            clampFilter(p);
            Curve c, trial;
            peqCurve(p, c);
            for (int i = 0; i < GRID; i++) trial.db[i] = total.db[i] - parts[k].db[i] + c.db[i];
            float v = cost(trial);
            if (v < current) { current = v; out.filter[k] = p; parts[k] = c; total = trial; }
          }
    }
  }
  // Übersteuerungsreserve in Höhe der stärksten Anhebung
  eqResponse(out, total);
  out.trimDb = -std::max(0.0f, *std::max_element(total.db, total.db + GRID));
  return info;
}

void applyBalance(EqSet& l, EqSet& r, const Response& roomL, const Response& roomR) {
  // Pegel nach der Korrektur am Hörplatz vergleichen
  Curve el, er;
  eqResponse(l, el);
  eqResponse(r, er);
  for (int i = 0; i < GRID; i++) {
    el.db[i] += roomL.level.db[i] + l.trimDb;
    er.db[i] += roomR.level.db[i] + r.trimDb;
  }
  float d = meanDb(el, 300, 3000) - meanDb(er, 300, 3000);
  d = std::min(std::max(d, -6.0f), 6.0f);
  if (d > 0) l.trimDb -= d; else r.trimDb += d;
}

// ---------------------------------------------------------------- Simulation
namespace {
struct SimSpeaker { Biquad b[7]; float gain; int delay; };
SimSpeaker makeSim(int v) {
  SimSpeaker s;
  float d = (v % 5) * 0.06f;
  s.b[0] = highpass(65, 0.8f);                       // kleine Box ohne Tiefbass
  s.b[1] = peaking(92 * (1 + d), 9 - (v % 3), 4);    // Raumdröhnen
  s.b[2] = peaking(170 * (1 - d), -5, 3);
  s.b[3] = peaking(1300, 3.5f, 1.2f);
  s.b[4] = peaking(3200, -4, 1.5f);
  s.b[5] = peaking(8000, 4, 1.4f);
  s.b[6] = lowpass(19000, 0.7f);
  s.gain = powf(10, (-20 - (v & 1) * 2) / 20.0f);    // rechts 2 dB leiser
  s.delay = 300 + v * 37;
  return s;
}
}  // namespace

float simulatedDb(int v, float f) {
  SimSpeaker s = makeSim(v);
  float d = 20 * log10f(s.gain);
  for (auto& b : s.b) d += responseDb(b, f);
  return d;
}

void simulate(const float* sweep, float amplitude, float* cap, int v, float noiseRms) {
  SimSpeaker s = makeSim(v);
  BiquadState st[7];
  uint32_t rnd = 12345 + v;
  for (int i = 0; i < CAPTURE_N; i++) {
    int k = i - s.delay;
    float x = (k >= 0 && k < SWEEP_N) ? sweep[k] * amplitude : 0;
    for (int j = 0; j < 7; j++) x = process(s.b[j], st[j], x);
    x *= s.gain;
    rnd = rnd * 1664525u + 1013904223u;
    float n = ((int32_t)rnd) / 2147483648.0f * 1.732f;
    cap[i] = x + 0.05f * x * x + noiseRms * n;       // etwas Klirr und Rauschen
  }
}

}  // namespace dsp
