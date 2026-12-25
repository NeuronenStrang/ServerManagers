#pragma once
#include <functional>
#include "dsp.h"
#include "es8388.h"

namespace audio {
bool begin();                       // false: kein Codec -> Demo-Modus
void setVolume(float db);
void setSound(const dsp::EqSet* left, const dsp::EqSet* right, const dsp::Tone& tone, float lowHz);  // nullptr = ohne Korrektur
void levels(float& l, float& r, int reader = 0);   // Spitzenpegel seit dem letzten Aufruf dieses Lesers (0 Anzeige, 1 App)
void mute(bool on);

enum class Result { Ok, Aborted, DeviceError };
// Schaltet Musik ab, spielt `play` auf einem Kanal und nimmt gleichzeitig auf (blockiert).
Result playRecord(const float* play, int nPlay, float amplitude, int channel, Input input,
                  float* capture, int nCapture, const std::function<bool(float)>& onProgress);
void endMeasurement();              // zurück zur Musik
}  // namespace audio
