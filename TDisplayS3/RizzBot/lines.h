// Anmachsprueche des Rizz Bots. Einfach eigene Zeilen ergaenzen,
// die Anzahl wird automatisch gezaehlt.
#pragma once

struct RizzCategory {
  const char* name;
  const char* const* lines;
  int count;
};

static const char* const LINES_KLASSIKER[] = {
  "Hat es wehgetan, als du vom Himmel gefallen bist?",
  "Glaubst du an Liebe auf den ersten Blick, oder soll ich nochmal vorbeilaufen?",
  "Ich hab mich verlaufen. Zeigst du mir den Weg zu deinem Herzen?",
  "Du hast da was im Gesicht. Ach nein, das ist nur pure Schönheit.",
  "Hast du eine Karte? Ich verliere mich ständig in deinen Augen.",
  "Mein Lieblingsplatz auf der Welt ist irgendwo neben dir.",
  "Deine Hand sieht schwer aus. Soll ich sie für dich halten?",
  "Ich würde dir die Sterne schenken, aber neben dir leuchten die eh nur halb so hell.",
  "Ist hier gerade die Sonne aufgegangen, oder hast du gelächelt?",
  "Ich bin kein Fotograf, aber ich sehe uns zwei schon zusammen vor mir.",
};

static const char* const LINES_NERD[] = {
  "Bist du WLAN? Ich spüre nämlich eine starke Verbindung.",
  "Du bist wie ein Semikolon: Ohne dich läuft bei mir gar nichts;",
  "Bist du Bluetooth? Ich will mich sofort mit dir koppeln.",
  "Wenn du ein Bug wärst, würde ich dich als Feature behalten.",
  "Du hast mein Herz ohne Passwort entsperrt.",
  "Bist du ein Kondensator? Ich spüre da eine Spannung zwischen uns.",
  "Ich bin nur ein kleiner ESP32, aber für dich bringe ich mein Display zum Leuchten.",
  "Sind wir eine Datenbank? Ich hätte gern eine feste Relation mit dir.",
  "Mein Herz hat gerade einen Stack Overflow.",
  "Wir gehören zusammen wie Strg+C und Strg+V.",
  "Du bist der Grund, warum mein Akku bei 1% noch durchhält.",
};

static const char* const LINES_GAMER[] = {
  "Willst du mein Player 2 sein?",
  "Bist du ein Speicherpunkt? Bei dir will ich nämlich bleiben.",
  "Du bist das seltenste Loot, das ich je gefunden habe.",
  "Mein Ping ist hoch, aber mein Interesse an dir ist höher.",
  "Mit dir wäre sogar der Ladebildschirm spannend.",
  "Du bist kein Bosskampf, aber mein Herz rast trotzdem.",
  "Lass uns das Leben im Koop-Modus spielen.",
  "Wenn das hier ARK wäre, würde ich dich sofort zähmen. Mit Beeren und viel Geduld.",
  "Für dich würde ich sogar die Eskort-Mission nochmal spielen.",
  "Seit ich dich gesehen habe, brauche ich keinen Respawn mehr.",
};

static const char* const LINES_ESSEN[] = {
  "Bist du ein Döner? Du bist nämlich alles, was ich nach Mitternacht will.",
  "Du bist der Käse auf meiner Pizza.",
  "Ich mag dich mehr als Pommes. Und ich mag Pommes SEHR.",
  "Bist du Kaffee? Ohne dich komme ich morgens nicht in die Gänge.",
  "Wir passen zusammen wie Nutella und Brötchen.",
  "Bist du eine Brezel? Ich bin nämlich total verdreht wegen dir.",
  "Ich würde mein letztes Stück Pizza mit dir teilen. Das ist wahre Liebe.",
  "Du bist süßer als Zuckerwatte auf der Kirmes.",
  "Bist du eine Zwiebel? Mir kommen die Tränen, so schön bist du.",
};

static const char* const LINES_CRINGE[] = {
  "Bist du Google? Du hast nämlich alles, wonach ich suche.",
  "Ich hab meine Nummer verloren. Kann ich deine haben?",
  "Bist du ein Stromausfall? Seit du da bist, sehe ich nichts anderes mehr.",
  "Bist du ein Zauberer? Wenn ich dich ansehe, verschwinden alle anderen.",
  "Bist du Mathe? Du machst mich fertig, aber ich komme nicht von dir los.",
  "Wenn du ein Gemüse wärst, wärst du ein Süßkartöffelchen.",
  "Bist du müde? Du läufst mir nämlich schon den ganzen Tag im Kopf herum.",
  "Hast du einen Namen, oder darf ich dich einfach meins nennen?",
  "Bist du ein Parkverbot? Ich bleibe trotzdem stehen.",
};

#define RIZZ_COUNT(a) int(sizeof(a) / sizeof(a[0]))

static const RizzCategory CATEGORIES[] = {
  { "Klassiker", LINES_KLASSIKER, RIZZ_COUNT(LINES_KLASSIKER) },
  { "Nerd",      LINES_NERD,      RIZZ_COUNT(LINES_NERD) },
  { "Gamer",     LINES_GAMER,     RIZZ_COUNT(LINES_GAMER) },
  { "Essen",     LINES_ESSEN,     RIZZ_COUNT(LINES_ESSEN) },
  { "Cringe",    LINES_CRINGE,    RIZZ_COUNT(LINES_CRINGE) },
};
static const int NUM_CATEGORIES = RIZZ_COUNT(CATEGORIES);
