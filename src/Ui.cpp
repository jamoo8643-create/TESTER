#include "Ui.h"

#include <M5Cardputer.h>
#include "AudioEngine.h"
#include "Deck.h"
#include "InputMap.h"
#include "SampleLoader.h"
#include "Sequencer.h"

namespace {
constexpr int kScreenW = 240;
constexpr int kScreenH = 135;
constexpr uint32_t kRefreshUs = 45000;  // ~22 fps

constexpr uint16_t kBg = TFT_BLACK;
constexpr uint16_t kText = TFT_WHITE;
constexpr uint16_t kMuted = TFT_LIGHTGREY;
constexpr uint16_t kDim = TFT_DARKGREY;
constexpr uint16_t kAccent = TFT_CYAN;
constexpr uint16_t kAccentB = TFT_MAGENTA;
constexpr uint16_t kPlay = TFT_GREEN;
constexpr uint16_t kFocus = TFT_YELLOW;
constexpr uint16_t kRec = TFT_RED;
constexpr uint16_t kFrame = TFT_NAVY;

// Deck boxes
constexpr int kDeckY = 16;
constexpr int kDeckH = 58;
constexpr int kDeckAx = 2;
constexpr int kDeckBx = 122;
constexpr int kDeckW = 116;

constexpr int kXfadeY = 78;
constexpr int kXfadeH = 12;

constexpr int kStepY = 95;
constexpr int kStepH = 18;

constexpr int kStatusY = 117;

auto& D = M5Cardputer.Display;

void textAt(int x, int y, const char* s, uint16_t fg, uint16_t bg) {
  D.setTextColor(fg, bg);
  D.setTextSize(1);
  D.setCursor(x, y);
  D.print(s);
}

// Draw text inside a fixed-width field, clearing the field first.
void field(int x, int y, int w, const char* s, uint16_t fg, uint16_t bg = kBg) {
  D.fillRect(x, y, w, 10, bg);
  D.setTextColor(fg, bg);
  D.setTextSize(1);
  D.setCursor(x, y);
  D.print(s);
}

void hbar(int x, int y, int w, int h, int permille, uint16_t fg, uint16_t frame) {
  D.drawRect(x, y, w, h, frame);
  D.fillRect(x + 1, y + 1, w - 2, h - 2, kBg);
  int fill = (int)((long)(w - 2) * permille / 1000);
  if (fill < 0) fill = 0;
  if (fill > w - 2) fill = w - 2;
  if (fill > 0) D.fillRect(x + 1, y + 1, fill, h - 2, fg);
}

void truncName(char* out, size_t cap, const char* in, size_t maxChars) {
  size_t n = strlen(in);
  if (n <= maxChars) {
    strncpy(out, in, cap - 1);
    out[cap - 1] = 0;
    return;
  }
  size_t keep = maxChars > 1 ? maxChars - 1 : 1;
  if (keep > cap - 2) keep = cap - 2;
  memcpy(out, in, keep);
  out[keep] = '~';
  out[keep + 1] = 0;
}
}  // namespace

void Ui::begin() {
  D.setRotation(1);
  D.setTextWrap(false);
  D.fillScreen(kBg);
}

void Ui::showIntro() {
  D.fillScreen(kBg);
  D.setTextSize(2);
  D.setTextColor(kAccent, kBg);
  D.setCursor(40, 40);
  D.print("POCKET DJ");
  D.setTextColor(kAccentB, kBg);
  D.setCursor(96, 64);
  D.print("808");
  D.setTextSize(1);
  D.setTextColor(kMuted, kBg);
  D.setCursor(44, 100);
  D.print("two decks + drum machine");
  uint32_t t0 = millis();
  while (millis() - t0 < 1400) {
    M5Cardputer.update();
    if (M5Cardputer.Keyboard.isPressed()) break;
    delay(10);
  }
  D.fillScreen(kBg);
  _dirty = true;
}

void Ui::showFatal(const char* message) {
  D.fillScreen(kBg);
  textAt(6, 10, "POCKET DJ 808", kRec, kBg);
  textAt(6, 30, message, kText, kBg);
}

void Ui::nextView() {
  _view = static_cast<UiView>((static_cast<uint8_t>(_view) + 1) % 3);
  _dirty = true;
}

void Ui::selectPad(int delta) {
  int p = (int)_selectedPad + delta;
  while (p < 0) p += kPadCount;
  _selectedPad = (uint8_t)(p % kPadCount);
}

void Ui::selectStep(int delta) {
  int s = (int)_selectedStep + delta;
  while (s < 0) s += kStepCount;
  _selectedStep = (uint8_t)(s % kStepCount);
}

void Ui::setStatus(const char* status) {
  strncpy(_status, status ? status : "", sizeof(_status) - 1);
  _status[sizeof(_status) - 1] = 0;
}

void Ui::drawStaticChrome(const Deck& deckA, const Deck& deckB) {
  D.fillScreen(kBg);
  // header separator
  D.drawFastHLine(0, 13, kScreenW, kFrame);
  if (_view == UiView::Mix) {
    D.drawRect(kDeckAx, kDeckY, kDeckW, kDeckH, kFrame);
    D.drawRect(kDeckBx, kDeckY, kDeckW, kDeckH, kFrame);
  }
}

void Ui::drawHeader(const Sequencer& seq, const AudioEngine& audio) {
  textAt(2, 3, "POCKET DJ 808", kAccent, kBg);
  char buf[24];
  snprintf(buf, sizeof(buf), "%3u BPM", seq.bpm());
  field(132, 3, 54, buf, seq.playing() ? kPlay : kMuted);
  const char* v = (_view == UiView::Mix) ? "MIX" : (_view == UiView::Steps ? "SEQ" : "HELP");
  field(196, 3, 42, v, kFocus);
}

void Ui::drawDeck(int x, const Deck& deck, bool selected) {
  uint16_t accent = (x == kDeckAx) ? kAccent : kAccentB;
  // selection border
  D.drawRect(x, kDeckY, kDeckW, kDeckH, selected ? kFocus : kFrame);

  char buf[28];
  snprintf(buf, sizeof(buf), "%s", (x == kDeckAx) ? "DECK A" : "DECK B");
  field(x + 4, kDeckY + 3, 60, buf, accent);

  char tn[22];
  truncName(tn, sizeof(tn), deck.loaded() ? deck.trackName() : "<empty>", 17);
  field(x + 4, kDeckY + 15, kDeckW - 8, tn, deck.loaded() ? kText : kDim);

  const char* state = deck.playing() ? "PLAY" : "PAUSE";
  field(x + 4, kDeckY + 27, 40, state, deck.playing() ? kPlay : kMuted);
  field(x + 56, kDeckY + 27, 56, deck.looping() ? "LOOP" : "1-SHOT",
        deck.looping() ? kAccent : kDim);

  int pct = deck.pitchPercent();
  snprintf(buf, sizeof(buf), "PITCH %+d%%", pct);
  field(x + 4, kDeckY + 39, kDeckW - 8, buf, pct == 0 ? kMuted : kFocus);

  hbar(x + 4, kDeckY + 50, kDeckW - 8, 5, deck.loaded() ? deck.positionPermille() : 0,
       accent, kDim);
}

void Ui::drawCrossfader(uint8_t crossfade) {
  textAt(2, kXfadeY - 10, "A", kAccent, kBg);
  textAt(kScreenW - 8, kXfadeY - 10, "B", kAccentB, kBg);
  int x = 14, w = kScreenW - 28;
  D.drawRect(x, kXfadeY, w, kXfadeH, kFrame);
  D.fillRect(x + 1, kXfadeY + 1, w - 2, kXfadeH - 2, kBg);
  // track centre line
  D.drawFastHLine(x + 1, kXfadeY + kXfadeH / 2, w - 2, kDim);
  int pos = x + 1 + (int)((long)(w - 6) * crossfade / 100);
  D.fillRect(pos, kXfadeY + 1, 4, kXfadeH - 2, kFocus);
}

void Ui::drawStepRow(const Sequencer& seq, const SampleLoader& samples) {
  const Pattern& pat = seq.pattern();
  uint8_t sel = _selectedPad;
  uint16_t bit = (uint16_t)(1u << sel);
  int x0 = 4, w = kScreenW - 8;
  int cellW = w / kStepCount;
  for (uint8_t i = 0; i < kStepCount; ++i) {
    int cx = x0 + i * cellW;
    bool on = (pat.steps[i].triggerMask & bit) != 0;
    bool head = seq.playing() && (seq.currentStep() == i);
    uint16_t fill = on ? kAccent : kBg;
    D.fillRect(cx + 1, kStepY + 1, cellW - 2, kStepH - 2, fill);
    uint16_t edge = head ? kFocus : ((i % 4 == 0) ? kMuted : kFrame);
    D.drawRect(cx, kStepY, cellW, kStepH, edge);
  }
  char buf[28];
  snprintf(buf, sizeof(buf), "PAD %s", samples.pad(sel).label);
  field(4, kStepY + kStepH + 2, 110, buf, kAccent);
  field(120, kStepY + kStepH + 2, 70, seq.recording() ? "REC" : "", kRec);
}

void Ui::drawStepsView(const Sequencer& seq, const SampleLoader& samples) {
  // pad selector
  char buf[40];
  snprintf(buf, sizeof(buf), "EDIT PAD: %-6s   STEP %02u", samples.pad(_selectedPad).label,
           _selectedStep + 1);
  field(4, 18, kScreenW - 8, buf, kFocus);

  const Pattern& pat = seq.pattern();
  uint16_t bit = (uint16_t)(1u << _selectedPad);
  int x0 = 4, w = kScreenW - 8;
  int cellW = w / kStepCount;
  int gy = 36, gh = 40;
  for (uint8_t i = 0; i < kStepCount; ++i) {
    int cx = x0 + i * cellW;
    bool on = (pat.steps[i].triggerMask & bit) != 0;
    bool head = seq.playing() && (seq.currentStep() == i);
    bool selStep = (i == _selectedStep);
    D.fillRect(cx + 1, gy + 1, cellW - 2, gh - 2, on ? kAccent : kBg);
    uint16_t edge = selStep ? kFocus : (head ? kPlay : ((i % 4 == 0) ? kMuted : kFrame));
    D.drawRect(cx, gy, cellW, gh, edge);
  }
  field(4, 82, kScreenW - 8, "; ' step   , . pad   pad key: toggle", kMuted);
}

void Ui::drawHelp() {
  const char* lines[] = {
      "DECK A: 1 play 2 cue 3/4 pitch t loop",
      "DECK B: 7 play 8 cue 9/0 pitch y loop",
      "TRACK : o=deckA  p=deckB  next .wav",
      "XFADE : ,=A  .=B  /=center",
      "DRUMS : q w e r a s d f z x c v",
      "SEQ   : space play  enter rec  tab view",
      "TEMPO : [ ] bpm    VOL: - / =",
      "EXIT  : Shift+Q to Cypher OS",
  };
  int y = 18;
  for (auto l : lines) {
    textAt(4, y, l, kText, kBg);
    y += 14;
  }
}

void Ui::drawStatus(const AudioEngine& audio) {
  char buf[48];
  snprintf(buf, sizeof(buf), "VOL %3u", audio.masterVolume());
  field(190, kStatusY, 48, buf, kMuted);
  char st[32];
  truncName(st, sizeof(st), _status, 29);
  field(2, kStatusY, 186, st, kAccent);
}

void Ui::update(uint64_t nowUs, const Sequencer& seq, const SampleLoader& samples,
                const AudioEngine& audio, const Deck& deckA, const Deck& deckB,
                uint8_t crossfade) {
  if (!_dirty && (nowUs - _lastDrawUs) < kRefreshUs) return;
  _lastDrawUs = nowUs;

  if (_dirty || _view != _drawnView) {
    drawStaticChrome(deckA, deckB);
    _drawnView = _view;
    _dirty = false;
  }

  drawHeader(seq, audio);
  switch (_view) {
    case UiView::Mix:
      drawDeck(kDeckAx, deckA, _selectedDeck == 0);
      drawDeck(kDeckBx, deckB, _selectedDeck == 1);
      drawCrossfader(crossfade);
      drawStepRow(seq, samples);
      break;
    case UiView::Steps:
      drawStepsView(seq, samples);
      break;
    case UiView::Help:
      drawHelp();
      break;
  }
  drawStatus(audio);
}
