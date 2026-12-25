// Einmess-Verstärker für LilyGo T-Display S3 + ES8388. Anleitung: README.md, Verdrahtung: src/config.h
#include <Arduino.h>
#include "src/app.h"

SET_LOOP_TASK_STACK_SIZE(48 * 1024);  // die Equalizer-Berechnung arbeitet mit großen Kurven

void setup() { appSetup(); }
void loop() { appLoop(); }
