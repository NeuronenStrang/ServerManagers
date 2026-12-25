// Gemeinsamer Zustand: geschrieben vom Hauptablauf (app.cpp), gelesen von der App-Schnittstelle (api.cpp).
#pragma once
#include <Arduino.h>
#include "store.h"

struct Screen {
  enum Kind { Home, Menu, Message, Progress, Graph };
  uint32_t seq = 0;            // ändert sich bei jeder neuen Seite; Tasten der App gelten nur für ihre Seite
  Kind kind = Home;
  char title[48] = "", text[200] = "", left[32] = "", right[32] = "";
  char items[6][48];
  int count = 0, selected = 0;
  float progress = 0;
  bool warning = false;
};

struct State {
  store::Settings settings;
  store::Profile profile;      // aktives Profil; im Demo-Modus das zuletzt simulierte
  store::Profile preview;      // frisch berechnet, noch nicht gespeichert
  bool hasPreview = false;
  bool hasProfile = false, demo = false;
  bool haveMicCal = false, haveRefMic = false, haveReference = false;
  bool used[store::PROFILES] = {};
  char names[store::PROFILES][25] = {};
  uint32_t rev = 0;            // steigt, wenn sich Kurven, Profile oder Kalibrierungen ändern
  char id[5] = "0000";         // letzte Stellen der Hardware-Adresse
  Screen screen;
};
extern State state;

class Lock {
 public:
  Lock();
  ~Lock();
};

// Aufträge der App an den Hauptablauf
struct Command {
  enum Type { Key, Select, Volume, EqOn, Tone, UseProfile, Target, Rename, Delete, Start, DeviceName, Reload, Mute };
  Type type;
  int32_t value;
  uint32_t seq;
  dsp::Tone tone;
  char text[25];
};
bool sendCommand(const Command& c);   // false = Warteschlange voll
