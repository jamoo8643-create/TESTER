#include "Deck.h"

#include <M5Cardputer.h>
#include <SD.h>

// ---- shared buffer-release dispatch -------------------------------------
static Deck* g_decks = nullptr;
static uint8_t g_deckCount = 0;

static void deckReleaseDispatch(void* /*args*/, const void* data, uint8_t /*channel*/) {
  for (uint8_t i = 0; i < g_deckCount; ++i) {
    g_decks[i].onBufferReleased(data);
  }
}

void Deck::installReleaseCallback(Deck* decks, uint8_t count) {
  g_decks = decks;
  g_deckCount = count;
  M5Cardputer.Speaker.setBufferReleaseCallback(nullptr, &deckReleaseDispatch);
}

// ---- little-endian helpers ----------------------------------------------
static uint16_t rd16(File& f) {
  uint8_t b[2];
  if (f.read(b, 2) != 2) return 0;
  return (uint16_t)b[0] | ((uint16_t)b[1] << 8);
}
static uint32_t rd32(File& f) {
  uint8_t b[4];
  if (f.read(b, 4) != 4) return 0;
  return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

// -------------------------------------------------------------------------
void Deck::begin(uint8_t channel, const char* label) {
  _channel = channel;
  strncpy(_label, label ? label : "DECK", sizeof(_label) - 1);
  _label[sizeof(_label) - 1] = 0;
  strncpy(_trackName, "<empty>", sizeof(_trackName) - 1);
}

void Deck::unload() {
  pause();
  if (_file) _file.close();
  _loaded = false;
  _dataStart = _dataLen = _pos = 0;
  strncpy(_trackName, "<empty>", sizeof(_trackName) - 1);
}

bool Deck::load(const char* absolutePath) {
  unload();
  File f = SD.open(absolutePath, FILE_READ);
  if (!f) return false;

  char riff[4];
  if (f.read((uint8_t*)riff, 4) != 4 || memcmp(riff, "RIFF", 4) != 0) { f.close(); return false; }
  rd32(f);  // overall size
  char wave[4];
  if (f.read((uint8_t*)wave, 4) != 4 || memcmp(wave, "WAVE", 4) != 0) { f.close(); return false; }

  uint16_t fmt = 0, channels = 1, bits = 16;
  uint32_t rate = 16000, dataOff = 0, dataLen = 0;
  bool haveFmt = false, haveData = false;

  while (f.available() >= 8 && !(haveFmt && haveData)) {
    char id[4];
    if (f.read((uint8_t*)id, 4) != 4) break;
    uint32_t sz = rd32(f);
    uint32_t chunkStart = f.position();
    if (memcmp(id, "fmt ", 4) == 0) {
      fmt = rd16(f);
      channels = rd16(f);
      rate = rd32(f);
      rd32(f);          // byte rate
      rd16(f);          // block align
      bits = rd16(f);
      haveFmt = true;
    } else if (memcmp(id, "data", 4) == 0) {
      dataOff = chunkStart;
      dataLen = sz;
      haveData = true;
    }
    uint32_t next = chunkStart + sz + (sz & 1);  // chunks are word-aligned
    f.seek(next);
  }

  if (!haveFmt || !haveData || dataLen == 0 || (fmt != 1) || (bits != 8 && bits != 16) || channels < 1 || channels > 2) {
    f.close();
    return false;
  }

  _file = f;
  _channels = (uint8_t)channels;
  _bits = (uint8_t)bits;
  _frameBytes = (uint16_t)(channels * (bits / 8));
  if (_frameBytes == 0) _frameBytes = 2;
  _baseRate = rate ? rate : 16000;
  _dataStart = dataOff;
  _dataLen = dataLen;
  _pos = 0;
  _file.seek(_dataStart);
  _loaded = true;
  _playing = false;
  _busy[0] = _busy[1] = false;
  _idx = 0;

  // Track name = file name without directory/extension.
  const char* slash = strrchr(absolutePath, '/');
  const char* name = slash ? slash + 1 : absolutePath;
  strncpy(_trackName, name, sizeof(_trackName) - 1);
  _trackName[sizeof(_trackName) - 1] = 0;
  char* dot = strrchr(_trackName, '.');
  if (dot) *dot = 0;
  return true;
}

void Deck::setPitchPercent(int pct) {
  _pitchPct = constrain(pct, -50, 50);
}
void Deck::nudgePitch(int deltaPct) {
  setPitchPercent(_pitchPct + deltaPct);
}
uint32_t Deck::scaledRate() const {
  int32_t r = (int32_t)((int64_t)_baseRate * (100 + _pitchPct) / 100);
  if (r < 4000) r = 4000;
  if (r > 48000) r = 48000;
  return (uint32_t)r;
}

void Deck::applyChannelVolume(uint8_t vol) {
  M5Cardputer.Speaker.setChannelVolume(_channel, vol);
}

void Deck::play() {
  if (!_loaded) return;
  _file.seek(_dataStart + _pos);
  _playing = true;
}

void Deck::pause() {
  _playing = false;
  M5Cardputer.Speaker.stop(_channel);
  _busy[0] = _busy[1] = false;
}

void Deck::togglePlay() {
  if (_playing) pause();
  else play();
}

void Deck::cue() {
  bool wasPlaying = _playing;
  M5Cardputer.Speaker.stop(_channel);
  _busy[0] = _busy[1] = false;
  _idx = 0;
  _pos = 0;
  if (_loaded) _file.seek(_dataStart);
  _playing = wasPlaying;
}

void Deck::stop() {
  pause();
  _pos = 0;
  _idx = 0;
  if (_loaded) _file.seek(_dataStart);
}

uint16_t Deck::positionPermille() const {
  if (_dataLen == 0) return 0;
  return (uint16_t)((uint64_t)_pos * 1000ULL / _dataLen);
}

void Deck::onBufferReleased(const void* data) {
  if (data == _buf[0]) _busy[0] = false;
  else if (data == _buf[1]) _busy[1] = false;
}

int32_t Deck::fillBuffer(uint8_t* dst, size_t want) {
  if (_dataLen == 0) return 0;
  want -= (want % _frameBytes);  // whole frames only
  size_t got = 0;
  while (got < want) {
    uint32_t remain = (_pos < _dataLen) ? (_dataLen - _pos) : 0;
    if (remain == 0) {
      if (_looping) {
        _pos = 0;
        _file.seek(_dataStart);
        remain = _dataLen;
      } else {
        break;
      }
    }
    size_t chunk = (size_t)min((uint32_t)(want - got), remain);
    int r = _file.read(dst + got, chunk);
    if (r <= 0) break;
    got += (size_t)r;
    _pos += (uint32_t)r;
  }
  return (int32_t)got;
}

bool Deck::queueChunk() {
  uint8_t slot = _idx;
  if (_busy[slot]) return false;

  uint32_t savedPos = _pos;
  int32_t n = fillBuffer(_buf[slot], kDeckBufferBytes);
  if (n <= 0) {
    _pos = savedPos;
    _playing = false;  // reached end of a non-looping track
    return false;
  }

  _busy[slot] = true;  // set before playRaw so a release can't be missed
  _len[slot] = (uint16_t)n;
  bool ok;
  if (_bits == 16) {
    ok = M5Cardputer.Speaker.playRaw((const int16_t*)_buf[slot], (size_t)(n / 2),
                                     scaledRate(), _channels > 1, 1, _channel, false);
  } else {
    ok = M5Cardputer.Speaker.playRaw((const uint8_t*)_buf[slot], (size_t)n,
                                     scaledRate(), _channels > 1, 1, _channel, false);
  }
  if (!ok) {
    _busy[slot] = false;
    _pos = savedPos;
    _file.seek(_dataStart + _pos);
    return false;
  }
  _idx ^= 1;
  return true;
}

void Deck::service() {
  if (!_playing || !_loaded) return;
  // Keep up to both wave slots queued; stop when full or a slot is still busy.
  for (uint8_t attempt = 0; attempt < 2; ++attempt) {
    if (M5Cardputer.Speaker.isPlaying(_channel) >= 2) break;
    if (!queueChunk()) break;
  }
}
