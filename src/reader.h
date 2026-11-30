// Pocket Reader - the reading screen: page mode and focus (one word at a time).
#pragma once
#include <Arduino.h>

namespace reader {

struct Prefs {
    uint8_t font = 1;
    uint8_t theme = 0;
    uint16_t wpm = 300;
    uint8_t startFocus = 1;   // open documents in focus mode
    uint8_t bright = 120;
    int8_t rot = -1;
    uint8_t focusSize = 1;    // 0 small, 1 normal, 2 large
};
Prefs& prefs();
void loadPrefs();
void savePrefs();

int fontCount();
const char* fontName(int i);

// Opens a document and runs the reader until the user leaves it.
// `startOffset` >= 0 jumps there instead of the saved position.
void open(const String& path, int32_t startOffset = -1);

// Remembers the last opened document for "Continue reading".
String lastPath();

}  // namespace reader
