// Schnittstelle für die App (JSON). Unabhängig vom Transport: WLAN (net.cpp) oder USB-Kabel zum Testen.
#pragma once
#include <Arduino.h>
#include <functional>

namespace api {
struct Request {
  String method, path;
  std::function<bool(const char*)> has;
  std::function<String(const char*)> arg;   // "plain" = Rohtext im Rumpf
};
struct Reply { int code; String json; };
Reply handle(const Request& r);
String info();                              // ohne Code lesbar: Kennung, Name, Version
Reply error(int code, const char* text);
}
