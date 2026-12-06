#include <Arduino.h>
#include <M5Cardputer.h>
#include <Preferences.h>
#include <SPI.h>
#include <SD.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_system.h>
#include "AudioEngine.h"
#include "Deck.h"
#include "InputMap.h"
#include "ProjectStore.h"
#include "SampleLoader.h"
#include "Sequencer.h"
#include "Ui.h"

// ---- globals -------------------------------------------------------------
static AudioEngine audio;
static SampleLoader samples;
static Sequencer seq;
static ProjectStore projects;
static Ui ui;
static Deck decks[kDeckCount];  // decks[0] = A (ch0), decks[1] = B (ch1)
static bool sdReady = false;

static constexpr const char* kKitPath = "kits/808.json";
static constexpr const char* kDecksDir = "/pocket-dj/decks";
static uint8_t crossfade = 50;  // 0 = full A, 100 = full B

// ---- Cypher OS return ----------------------------------------------------
static void returnToCypherOs(uint32_t delayMs = 250) {
  Preferences prefs;
  if (prefs.begin("cyputeros", false)) {
    prefs.putBool("returnOnce", true);
    prefs.putBool("bootToApp", false);
    prefs.end();
  }
  const esp_partition_t* launcher = esp_partition_find_first(
      ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, "app0");
  if (!launcher) {
    launcher = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, nullptr);
  }
  if (launcher) esp_ota_set_boot_partition(launcher);
  if (delayMs > 0) delay(delayMs);
  ESP.restart();
}

// ---- drum sequencer callback --------------------------------------------
static void triggerPad(uint8_t pad, uint8_t velocity) {
  audio.trigger(pad, velocity);
}

// ---- crossfader ----------------------------------------------------------
static void applyMix() {
  int a = 100 - (int)crossfade;
  int b = (int)crossfade;
  int av = (int)decks[0].gain() * a / 100;
  int bv = (int)decks[1].gain() * b / 100;
  decks[0].applyChannelVolume((uint8_t)constrain(av, 0, 255));
  decks[1].applyChannelVolume((uint8_t)constrain(bv, 0, 255));
}

// ---- track browser -------------------------------------------------------
static String pathBasename(const String& path) {
  int sl = path.lastIndexOf('/');
  return sl >= 0 ? path.substring(sl + 1) : path;
}
static String stemOf(const String& name) {
  int dot = name.lastIndexOf('.');
  return dot >= 0 ? name.substring(0, dot) : name;
}
static bool isWav(const String& name) {
  String n = name;
  n.toLowerCase();
  return n.endsWith(".wav");
}

static String pickNextWav(const char* dir, const char* curTrackName) {
  File d = SD.open(dir);
  if (!d || !d.isDirectory()) { if (d) d.close(); return String(); }
  bool haveCur = curTrackName && curTrackName[0] && strcmp(curTrackName, "<empty>") != 0;
  String first, chosen;
  bool takeNext = false;
  for (File f = d.openNextFile(); f; f = d.openNextFile()) {
    String base = pathBasename(String(f.name()));
    f.close();
    if (!isWav(base)) continue;
    String full = String(dir) + "/" + base;
    if (first.length() == 0) first = full;
    if (takeNext) { chosen = full; break; }
    if (haveCur && stemOf(base) == curTrackName) takeNext = true;
  }
  d.close();
  if (chosen.length() == 0) chosen = first;  // wrap, or first load
  return chosen;
}

static void loadNextTrack(uint8_t which) {
  if (!sdReady) { ui.setStatus("no SD"); return; }
  Deck& deck = decks[which];
  String p = pickNextWav(kDecksDir, deck.trackName());
  if (p.length() == 0) { ui.setStatus("no tracks in /decks"); return; }
  bool wasPlaying = deck.playing();
  if (deck.load(p.c_str())) {
    applyMix();
    if (wasPlaying) deck.play();
    char s[44];
    snprintf(s, sizeof(s), "%s <- %s", deck.label(), deck.trackName());
    ui.setStatus(s);
  } else {
    ui.setStatus("track load failed");
  }
  ui.force();
}

// ---- input ---------------------------------------------------------------
static void handleDrumPad(uint8_t pad) {
  if (ui.view() == UiView::Steps) {
    seq.toggleStep(ui.selectedStep(), pad, 110);
  }
  audio.trigger(pad, 120);
  if (seq.recording()) {
    seq.recordHit(pad, 120);
  }
  ui.force();
}

static void handleKey(char key, bool shift) {
  if ((key == 'Q' || key == 'q') && shift) {
    audio.panic();
    decks[0].pause();
    decks[1].pause();
    seq.stop();
    ui.setStatus("returning to Cypher OS");
    returnToCypherOs();
    return;
  }
  if ((key == 'S' || key == 's') && shift) {
    if (!sdReady) { ui.setStatus("no SD"); return; }
    Project project;
    projects.makeProject(project, "pocket-dj-jam", kKitPath, seq);
    projects.save("projects/pocket-dj-jam.json", project, samples);
    ui.setStatus(projects.lastMessage());
    return;
  }

  int8_t pad = keyToPad(key);
  if (pad >= 0) { handleDrumPad((uint8_t)pad); return; }

  switch (key) {
    // ---- Deck A ----
    case '1': decks[0].togglePlay(); ui.setSelectedDeck(0); ui.setStatus(decks[0].playing() ? "A play" : "A pause"); break;
    case '2': decks[0].cue(); ui.setSelectedDeck(0); ui.setStatus("A cue"); break;
    case '3': decks[0].nudgePitch(-1); ui.setSelectedDeck(0); break;
    case '4': decks[0].nudgePitch(1); ui.setSelectedDeck(0); break;
    case 't': case 'T': decks[0].toggleLooping(); ui.setSelectedDeck(0); ui.setStatus(decks[0].looping() ? "A loop" : "A 1-shot"); break;
    case 'o': case 'O': loadNextTrack(0); break;
    // ---- Deck B ----
    case '7': decks[1].togglePlay(); ui.setSelectedDeck(1); ui.setStatus(decks[1].playing() ? "B play" : "B pause"); break;
    case '8': decks[1].cue(); ui.setSelectedDeck(1); ui.setStatus("B cue"); break;
    case '9': decks[1].nudgePitch(-1); ui.setSelectedDeck(1); break;
    case '0': decks[1].nudgePitch(1); ui.setSelectedDeck(1); break;
    case 'y': case 'Y': decks[1].toggleLooping(); ui.setSelectedDeck(1); ui.setStatus(decks[1].looping() ? "B loop" : "B 1-shot"); break;
    case 'p': case 'P': loadNextTrack(1); break;

    // ---- crossfader (Mix view) / navigation (Steps view) ----
    case ',': case '<':
      if (ui.view() == UiView::Steps) { ui.selectPad(-1); }
      else { crossfade = (crossfade >= 5) ? crossfade - 5 : 0; applyMix(); }
      break;
    case '.': case '>':
      if (ui.view() == UiView::Steps) { ui.selectPad(1); }
      else { crossfade = (crossfade <= 95) ? crossfade + 5 : 100; applyMix(); }
      break;
    case '/': case '?':
      crossfade = 50; applyMix(); ui.setStatus("xfade center"); break;
    case ';': ui.selectStep(-1); break;
    case '\'': ui.selectStep(1); break;

    // ---- sequencer ----
    case ' ':
      seq.togglePlay(esp_timer_get_time());
      ui.setStatus(seq.playing() ? "seq play" : "seq stop");
      break;
    case '\n': case '\r':
      if (!seq.playing()) { seq.start(esp_timer_get_time()); seq.setRecording(true); }
      else { seq.toggleRecord(); }
      ui.setStatus(seq.recording() ? "record on" : "record off");
      break;
    case '\t': ui.nextView(); break;
    case '\b':
      if (ui.view() == UiView::Steps) { seq.clearStep(ui.selectedStep()); ui.setStatus("step cleared"); }
      else { audio.panic(); ui.setStatus("drum panic"); }
      break;
    case '`':
      audio.panic(); ui.setStatus("panic"); break;
    case 'n': case 'N':
      seq.clear(); ui.setStatus("new pattern"); break;
    case 'l': case 'L':
      if (sdReady) {
        Project project;
        if (projects.load("projects/demo-groove.json", project, samples)) {
          seq.setPattern(project.pattern);
        }
        ui.setStatus(projects.lastMessage());
      }
      break;

    // ---- tempo / master volume ----
    case '[': seq.adjustBpm(-5); ui.force(); break;
    case ']': seq.adjustBpm(5); ui.force(); break;
    case '-': case '_': audio.adjustMasterVolume(-10); ui.setStatus(audio.lastMessage()); break;
    case '=': case '+': audio.adjustMasterVolume(10); ui.setStatus(audio.lastMessage()); break;
    default: break;
  }
}

static void handleKeyboard() {
  if (!M5Cardputer.Keyboard.isChange() || !M5Cardputer.Keyboard.isPressed()) return;
  Keyboard_Class::KeysState state = M5Cardputer.Keyboard.keysState();
  for (char key : state.word) {
    if (key == ' ') continue;
    handleKey(key, state.shift);
  }
  if (state.space) handleKey(' ', state.shift);
  if (state.enter) handleKey('\n', state.shift);
  if (state.tab) handleKey('\t', state.shift);
  if (state.del) handleKey('\b', state.shift);
}

// ---- setup / loop --------------------------------------------------------
void setup() {
  Serial.begin(115200);
  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);
  ui.begin();
  ui.showIntro();
  ui.setStatus("boot");

  SPI.begin(40, 39, 14, 12);
  sdReady = SD.begin(12, SPI, 25000000);
  samples.begin(kSdRoot);

  if (sdReady) {
    SD.mkdir(kSdRoot);
    SD.mkdir("/pocket-dj/kits");
    SD.mkdir("/pocket-dj/projects");
    SD.mkdir("/pocket-dj/samples");
    SD.mkdir("/pocket-dj/decks");
    projects.begin(kSdRoot);
    if (!samples.loadKit(kKitPath)) {
      samples.createFallbackKit("kit missing");
    }
  } else {
    samples.createFallbackKit("SD missing");
    ui.setStatus("SD missing, fallback");
  }

  audio.begin(&samples);
  seq.begin(120);

  decks[0].begin(0, "A");
  decks[1].begin(1, "B");
  decks[0].setGain(220);
  decks[1].setGain(220);
  Deck::installReleaseCallback(decks, kDeckCount);

  if (sdReady) {
    decks[0].load("/pocket-dj/decks/loopA.wav");
    decks[1].load("/pocket-dj/decks/loopB.wav");
  }
  applyMix();

  Serial.printf("[djp] boot sd=%d kit=%s heap=%lu largest=%u\n",
                sdReady, samples.kitName(),
                static_cast<unsigned long>(ESP.getFreeHeap()),
                heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
  ui.force();
}

void loop() {
  M5Cardputer.update();
  uint64_t nowUs = esp_timer_get_time();

  handleKeyboard();
  seq.update(nowUs, triggerPad);
  decks[0].service();
  decks[1].service();
  applyMix();
  audio.update();
  ui.update(nowUs, seq, samples, audio, decks[0], decks[1], crossfade);
}
