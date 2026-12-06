#pragma once

#include <Arduino.h>
#include <FS.h>

// A streaming WAV "deck" for the Pocket DJ 808. Each deck owns one M5Unified
// virtual speaker channel (0 or 1) and streams a mono/stereo PCM WAV off the SD
// card using two alternating buffers, so track length is limited only by the
// card, not by RAM. Playback speed (and therefore pitch) is set by feeding the
// speaker a scaled sample rate; the crossfader/gain is the channel volume.
//
// playRaw() in M5Unified does NOT copy the buffer, it references it until the
// speaker task releases it. We register a single buffer-release callback (see
// Deck::installReleaseCallback) and only refill a buffer once it is released.

static constexpr size_t kDeckBufferBytes = 4096;  // ~128 ms per buffer @16k/16-bit mono
static constexpr uint8_t kDeckCount = 2;

class Deck {
public:
  void begin(uint8_t channel, const char* label);

  // Open a WAV file (absolute SD path). Returns false if it cannot be parsed.
  bool load(const char* absolutePath);
  void unload();

  void play();
  void pause();
  void togglePlay();
  void cue();        // jump to start (and keep playing if it was playing)
  void stop();       // pause + rewind to start

  void setLooping(bool looping) { _looping = looping; }
  void toggleLooping() { _looping = !_looping; }
  bool looping() const { return _looping; }

  // Pitch / tempo as a percentage offset, e.g. +8 = 8% faster & higher.
  void setPitchPercent(int pct);
  void nudgePitch(int deltaPct);
  int pitchPercent() const { return _pitchPct; }

  // 0-255 base level for this deck before the crossfader is applied.
  void setGain(uint8_t gain) { _gain = gain; }
  uint8_t gain() const { return _gain; }

  // Push the final channel volume (deck gain already folded in by the caller).
  void applyChannelVolume(uint8_t vol);

  // Call every loop: tops up the stream buffers while playing.
  void service();

  bool loaded() const { return _loaded; }
  bool playing() const { return _playing; }
  uint8_t channel() const { return _channel; }
  const char* label() const { return _label; }
  const char* trackName() const { return _trackName; }
  // 0..1000 playback position through the file (for a progress bar).
  uint16_t positionPermille() const;

  // Invoked by the global release callback when the speaker is done with a
  // buffer; matches by pointer and frees the slot for refilling.
  void onBufferReleased(const void* data);

  // Register the shared buffer-release dispatcher. Call once after Speaker.begin.
  static void installReleaseCallback(Deck* decks, uint8_t count);

private:
  bool queueChunk();        // read one chunk and hand it to the speaker
  int32_t fillBuffer(uint8_t* dst, size_t want);  // read bytes, honoring loop/EOF
  uint32_t scaledRate() const;

  uint8_t _channel = 0;
  char _label[8] = {0};
  char _trackName[28] = {0};

  File _file;
  uint32_t _dataStart = 0;   // byte offset of PCM data in the file
  uint32_t _dataLen = 0;     // bytes of PCM data
  uint32_t _pos = 0;         // bytes consumed from the start of data
  uint32_t _baseRate = 16000;
  uint8_t _channels = 1;
  uint8_t _bits = 16;
  uint16_t _frameBytes = 2;  // bytes per frame (channels * bits/8)

  bool _loaded = false;
  bool _playing = false;
  bool _looping = true;
  int _pitchPct = 0;
  uint8_t _gain = 220;

  uint8_t _buf[2][kDeckBufferBytes];
  volatile bool _busy[2] = {false, false};
  uint16_t _len[2] = {0, 0};  // valid bytes currently in each buffer
  uint8_t _idx = 0;           // next buffer to fill
};
