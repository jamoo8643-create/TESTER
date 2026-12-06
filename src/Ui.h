#pragma once

#include <Arduino.h>
#include "MpcTypes.h"

class AudioEngine;
class SampleLoader;
class Sequencer;
class Deck;

enum class UiView : uint8_t {
  Mix,
  Steps,
  Help
};

class Ui {
public:
  void begin();
  void showIntro();
  void showFatal(const char* message);
  void nextView();
  void selectPad(int delta);
  void selectStep(int delta);
  uint8_t selectedPad() const { return _selectedPad; }
  uint8_t selectedStep() const { return _selectedStep; }
  UiView view() const { return _view; }
  void setStatus(const char* status);
  void force() { _dirty = true; }

  void update(uint64_t nowUs, const Sequencer& seq, const SampleLoader& samples,
              const AudioEngine& audio, const Deck& deckA, const Deck& deckB,
              uint8_t crossfade);

private:
  void drawStaticChrome(const Deck& deckA, const Deck& deckB);
  void drawHeader(const Sequencer& seq, const AudioEngine& audio);
  void drawDeck(int x, const Deck& deck, bool selected);
  void drawCrossfader(uint8_t crossfade);
  void drawStepRow(const Sequencer& seq, const SampleLoader& samples);
  void drawStepsView(const Sequencer& seq, const SampleLoader& samples);
  void drawHelp();
  void drawStatus(const AudioEngine& audio);

  UiView _view = UiView::Mix;
  uint8_t _selectedPad = 0;
  uint8_t _selectedStep = 0;
  uint8_t _selectedDeck = 0;  // 0 = A, 1 = B (for < > track browse)
  uint64_t _lastDrawUs = 0;
  bool _dirty = true;
  UiView _drawnView = UiView::Help;  // forces first chrome draw
  char _status[80] = "ready";

public:
  uint8_t selectedDeck() const { return _selectedDeck; }
  void setSelectedDeck(uint8_t d) { _selectedDeck = d ? 1 : 0; }
};
