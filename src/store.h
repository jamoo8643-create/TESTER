// Pocket Reader - SD card layout, config file and reading stats.
#pragma once
#include <Arduino.h>
#include <SD.h>
#include <vector>

namespace store {

// SD layout
constexpr const char* ROOT = "/reader";
constexpr const char* BOOKS = "/reader/books";
constexpr const char* SHORT = "/reader/short";
constexpr const char* WIKI = "/reader/wiki";
constexpr const char* WEB = "/reader/web";
constexpr const char* AI = "/reader/ai";
constexpr const char* PHONE = "/reader/phone";
constexpr const char* STATE = "/reader/state";
constexpr const char* CONFIG = "/reader/config.txt";
constexpr const char* HIGHLIGHTS = "/reader/highlights.txt";

bool begin();
bool ok();

// config.txt: key=value lines. Several "wifi=SSID|password" lines are allowed.
void loadConfig();
String cfg(const char* key, const char* def = "");
std::vector<String> cfgAll(const char* key);
bool saveWifi(const String& ssid, const String& pass);
bool setCfg(const String& key, const String& value);   // replaces or adds key=value

// Turns a title into a safe file name ("The Moon!" -> "the-moon").
String slugify(const String& s, size_t max = 40);
String stateBase(const String& docPath);   // /reader/state/<hash>
String readTitle(const String& path);      // first "# " line, else file name
bool writeText(const String& path, const String& text);

// Per-document reading position.
struct Pos { uint32_t offset = 0; uint8_t mode = 255; };
Pos loadPos(const String& docPath);
void savePos(const String& docPath, const Pos& p);
void forgetDoc(const String& docPath);

// Daily goal / streak / totals.
struct Stats {
    uint32_t today = 0;        // day number (local), 0 = unknown clock
    uint32_t todayWords = 0;
    uint32_t streak = 0, bestStreak = 0;
    uint32_t lastGoalDay = 0;
    uint32_t totalWords = 0;
    uint32_t focusMs = 0, focusWords = 0;   // to compute average speed
    uint32_t goal = 1500;
};
Stats& stats();
void loadStats();
void addWords(uint32_t n, uint32_t focusMs = 0);
void saveStats();
uint32_t dayNumber();   // local day from the clock, or last known day

// Highlights saved from either reading mode.
void addHighlight(const String& title, const String& docPath, uint32_t offset, const String& text);

}  // namespace store
