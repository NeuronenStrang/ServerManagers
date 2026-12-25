// WLAN (eigenes oder Heimnetz), Webserver, Firmware-Update und Testzugang über USB.
#pragma once
#include <Arduino.h>

namespace net {
struct Status {
  const char* mode;    // "off", "ap", "connecting", "home"
  String ssid, ip;
  const char* error;   // letzter Verbindungsfehler oder ""
};
void begin();
Status status();
void setEnabled(bool on);
void joinHome(const String& ssid, const String& pass);
void forgetHome();
String scan();         // {"done":bool,"networks":[...]}
String apName();
}
