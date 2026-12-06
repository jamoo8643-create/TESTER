#pragma once

#include "MpcTypes.h"

// Pocket DJ 808 keyboard layout.
//
// Drum pads use the three letter rows (12 pads). The number row and a few
// symbols drive the two decks, the crossfader, tempo and master volume; those
// are handled directly in the main sketch, not here.
//
//   Deck A : 1 play/pause   2 cue     3 pitch-   4 pitch+   t loop
//   Deck B : 7 play/pause   8 cue     9 pitch-   0 pitch+   y loop
//   Xfade  : , toward A     . toward B   / center
//   Drums  : q w e r / a s d f / z x c v   (press in STEP view to toggle step)
//   Seq    : space play/stop   enter record   tab view   ` panic
//   Tempo  : - / = BPM down/up        Master vol : [ / ]
//   Browse : < > change selected deck's track      Shift+Q exit to Cypher OS

static constexpr char kPadKeys[kPadCount] = {
    'q', 'w', 'e', 'r',
    'a', 's', 'd', 'f',
    'z', 'x', 'c', 'v',
    0, 0, 0, 0};

inline int8_t keyToPad(char key) {
  if (key >= 'A' && key <= 'Z') {
    key = key - 'A' + 'a';
  }
  for (uint8_t i = 0; i < kPadCount; ++i) {
    if (kPadKeys[i] != 0 && kPadKeys[i] == key) {
      return i;
    }
  }
  return -1;
}

inline const char* defaultPadLabel(uint8_t pad) {
  static constexpr const char* labels[kPadCount] = {
      "KICK", "SN", "CHH", "OHH",
      "CLAP", "TOM", "RIM", "SHAK",
      "PERC", "FX1", "FX2", "BASS",
      "P13", "P14", "P15", "P16"};
  return pad < kPadCount ? labels[pad] : "PAD";
}
