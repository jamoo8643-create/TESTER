#include "AudioEngine.h"

#include <M5Cardputer.h>
#include "esp_timer.h"
#include "SampleLoader.h"

void AudioEngine::begin(SampleLoader* samples) {
  _samples = samples;
  M5Cardputer.Speaker.setVolume(_masterVolume);
  M5Cardputer.Speaker.begin();
  M5Cardputer.Speaker.setVolume(_masterVolume);
  snprintf(_lastMessage, sizeof(_lastMessage), "audio %u voices", kVoiceCount);
}

uint8_t AudioEngine::scaleVolume(uint8_t sampleVolume, uint8_t velocity) const {
  // Per-voice gain only; the global master is handled by Speaker.setVolume.
  uint32_t scaled = static_cast<uint32_t>(sampleVolume) * velocity / 127UL;
  return scaled > 255 ? 255 : scaled;
}

void AudioEngine::setMasterVolume(uint8_t volume) {
  _masterVolume = volume;
  M5Cardputer.Speaker.setVolume(_masterVolume);
  snprintf(_lastMessage, sizeof(_lastMessage), "master vol %u", _masterVolume);
}

void AudioEngine::adjustMasterVolume(int delta) {
  int next = static_cast<int>(_masterVolume) + delta;
  setMasterVolume(static_cast<uint8_t>(constrain(next, 0, 255)));
}

int8_t AudioEngine::allocateVoice(uint8_t pad) {
  for (uint8_t v = 0; v < kVoiceCount; ++v) {
    if (!M5Cardputer.Speaker.isPlaying(channelFor(v))) {
      return v;
    }
  }

  int8_t oldest = -1;
  uint32_t oldestMs = UINT32_MAX;
  for (uint8_t v = 0; v < kVoiceCount; ++v) {
    if (_voices[v].startedMs < oldestMs) {
      oldestMs = _voices[v].startedMs;
      oldest = v;
    }
  }

  if (oldest < 0) oldest = 0;
  M5Cardputer.Speaker.stop(channelFor(oldest));
  clearVisualVoice(oldest);
  return oldest;
}

void AudioEngine::clearVisualVoice(uint8_t voice) {
  if (voice >= kVoiceCount) return;
  _visualVoices[voice] = VisualVoice();
}

void AudioEngine::registerVisualVoice(uint8_t voice, uint8_t pad, const SampleMeta& sample, uint8_t gain, uint64_t nowUs) {
  if (voice >= kVoiceCount) return;
  VisualVoice& vv = _visualVoices[voice];
  vv.active = true;
  vv.pad = pad;
  vv.pcm = sample.pcm;
  vv.frameCount = sample.frameCount;
  vv.sampleRate = sample.sampleRate;
  vv.gain = gain;
  vv.startedUs = nowUs;
}

void AudioEngine::pruneVisualVoices(uint64_t nowUs) {
  for (uint8_t v = 0; v < kVoiceCount; ++v) {
    VisualVoice& vv = _visualVoices[v];
    if (!vv.active) continue;
    if (!M5Cardputer.Speaker.isPlaying(channelFor(v)) || !vv.pcm || vv.sampleRate == 0) {
      clearVisualVoice(v);
      continue;
    }
    uint64_t elapsedUs = nowUs > vv.startedUs ? nowUs - vv.startedUs : 0;
    uint64_t frame = (elapsedUs * vv.sampleRate) / 1000000ULL;
    if (frame >= vv.frameCount) {
      clearVisualVoice(v);
    }
  }
}

bool AudioEngine::trigger(uint8_t pad, uint8_t velocity) {
  if (!_samples || pad >= kPadCount || velocity == 0) return false;
  const SampleMeta* sample = _samples->getPadSample(pad);
  if (!sample || !sample->loaded || !sample->pcm) {
    snprintf(_lastMessage, sizeof(_lastMessage), "pad %u empty", pad + 1);
    return false;
  }

  int8_t voice = allocateVoice(pad);
  if (voice < 0) return false;
  uint8_t ch = channelFor(voice);

  uint8_t gain = scaleVolume(sample->volume, velocity);
  M5Cardputer.Speaker.setChannelVolume(ch, gain);
  bool ok = M5Cardputer.Speaker.playRaw(sample->pcm, sample->frameCount, sample->sampleRate, false, 1, ch, true);
  if (ok) {
    _voices[voice].pad = pad;
    _voices[voice].startedMs = millis();
    registerVisualVoice(voice, pad, *sample, gain, esp_timer_get_time());
    ++_triggerCount;
    snprintf(_lastMessage, sizeof(_lastMessage), "pad %u ch %u", pad + 1, ch);
  } else {
    clearVisualVoice(voice);
    snprintf(_lastMessage, sizeof(_lastMessage), "trigger failed");
  }
  return ok;
}

void AudioEngine::panic() {
  for (uint8_t v = 0; v < kVoiceCount; ++v) {
    M5Cardputer.Speaker.stop(channelFor(v));
    _voices[v] = Voice();
    clearVisualVoice(v);
  }
  snprintf(_lastMessage, sizeof(_lastMessage), "panic stop");
}

void AudioEngine::update() {
  pruneVisualVoices(esp_timer_get_time());
}

uint8_t AudioEngine::activeVoices() const {
  uint8_t count = 0;
  for (uint8_t v = 0; v < kVoiceCount; ++v) {
    if (M5Cardputer.Speaker.isPlaying(channelFor(v))) ++count;
  }
  return count;
}
