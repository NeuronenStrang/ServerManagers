// Messkern: Messton, Auswertung, Equalizer-Berechnung.
// Ohne Arduino-Abhängigkeiten, damit er auch am PC getestet werden kann (test/).
#pragma once
#include <cstddef>
#include <cstdint>

namespace dsp {

constexpr float FS = 48000.0f;
constexpr int GRID = 240;            // Frequenzraster 20 Hz .. 20 kHz, ca. 1/24 Oktave
constexpr int FFT_N = 1 << 18;
constexpr int SWEEP_N = 1 << 17;     // 2,7 s
constexpr int CAPTURE_N = SWEEP_N + 48000;   // 1 s Nachlauf: Raumklang und Rauschmessung
constexpr int PILOT_N = 16384;       // kurzer Ton zum Einpegeln
constexpr int MAX_FILTERS = 10;

struct Curve { float db[GRID]; };

struct Complex { float re, im; };

float gridFreq(int i);
int gridIndex(float f);
void smooth(const Curve& in, Curve& out, float octaves);
float meanDb(const Curve& c, float f1, float f2);

// ---- Filter ----
struct Biquad {
  float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
};
struct BiquadState { float z1 = 0, z2 = 0; };
inline float process(const Biquad& c, BiquadState& s, float x) {
  float y = c.b0 * x + s.z1;
  s.z1 = c.b1 * x - c.a1 * y + s.z2;
  s.z2 = c.b2 * x - c.a2 * y;
  return y;
}
Biquad peaking(float f, float gainDb, float q);
Biquad lowpass(float f, float q);
Biquad highpass(float f, float q);
Biquad shelf(float f, float gainDb, bool high);
float responseDb(const Biquad& b, float f);

// ---- Klangregler: persönlicher Geschmack, liegt über der Raumkorrektur ----
constexpr int TONE_FILTERS = 4;
constexpr float TONE_MAX_DB = 6.0f;
struct Tone { float bass, mid, treble; };   // je -6..+6 dB
// lowHz: tiefste Frequenz, die die Box schafft. Darunter wird Bass nie angehoben.
void toneFilters(const Tone& t, float lowHz, Biquad (&out)[TONE_FILTERS]);

struct Peq { float f, gain, q; };
struct EqSet {
  Peq filter[MAX_FILTERS];
  int32_t count;
  float trimDb;      // Gesamtpegel des Kanals (<= 0): Übersteuerungsreserve + Balance
};
void eqResponse(const EqSet& e, Curve& out);   // ohne trimDb
void toneResponse(const Tone& t, float lowHz, Curve& out);
// Zusätzliche Absenkung (<= 0), damit Korrektur plus Klangregler nicht übersteuern.
// Gilt für beide Kanäle gemeinsam, damit die Balance erhalten bleibt. eq darf nullptr sein.
float toneHeadroom(const EqSet* l, const EqSet* r, const Curve& tone);

// ---- Messung ----
void makeSweep(float* out, int n, float f1, float f2);  // Spitzenwert 1.0

// Arbeitsspeicher; wird vom Aufrufer angelegt (auf dem ESP32 im PSRAM).
struct Workspace {
  Complex* fft;       // FFT_N
  Complex* twiddle;   // FFT_N / 2
};
void initWorkspace(Workspace& w);
void fft(const Workspace& w, Complex* x, int n);

struct Response {
  Curve level;   // dB
  Curve snr;     // dB
};
// capture = Aufnahme des mit `amplitude` abgespielten Sweeps (CAPTURE_N Werte).
// windowMs: wie viel Raumanteil nach dem Direktschall mitzählt.
bool analyse(Workspace& w, const float* sweep, const float* capture, float amplitude,
             float windowMs, Response& out);

// ---- Kalibrierung ----
// Liest "Frequenz dB [Phase]" je Zeile, auch mit Dezimalkomma. Rückgabe: Zahl der Punkte, 0 = unbrauchbar.
int parseCurve(const char* text, size_t len, Curve& out);
void normaliseAt1k(Curve& c);
void subtract(Curve& a, const Curve& b);                       // a -= b
// Kalibrierung des Mikrofons = seine Messung minus Referenzmessung an derselben Stelle.
// false, wenn zu wenig Bereich sauber gemessen wurde.
bool deriveMicCal(const Response& mic, const Curve& reference, const Curve* referenceSnr, Curve& cal);

// ---- Equalizer-Berechnung ----
enum class Target : int32_t { Neutral, Room, Warm };
float targetDb(Target t, float f);
// Bass vom Hörplatz, Mitten/Höhen aus der Nahmessung.
void combine(const Response& nearField, const Response* room, Response& out);
void averagePower(Response& acc, const Response& add, int countBefore);
struct FitInfo { float refDb, lowHz, highHz; };
FitInfo fitEq(const Response& r, Target t, EqSet& out);
// Balance aus den Hörplatzmessungen; dämpft nur den lauteren Kanal (max. 6 dB).
void applyBalance(EqSet& l, EqSet& r, const Response& roomL, const Response& roomR);

// ---- Simulation (Demo-Modus und Tests) ----
// Künstlicher Lautsprecher im Raum. variant ändert die Raummoden.
void simulate(const float* sweep, float amplitude, float* capture, int variant, float noiseRms);
float simulatedDb(int variant, float f);

}  // namespace dsp
