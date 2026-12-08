#pragma once

#include <Arduino.h>
#include "pcm_config.h"

// A2DP → 8-bit unsigned mono @ PCM_SAMPLE_RATE_HZ ring buffer.
// Designed to keep the A2DP callback short (batch writes, few critical sections).

namespace BtPcm {

// Power-of-two capacity (~1.5 s at 44.1 kHz)
static const size_t RING_BITS = 16;
static const size_t RING_CAP = size_t(1) << RING_BITS;  // 65536
static const size_t RING_MASK = RING_CAP - 1;

// Wait for this much audio before RF starts after connect/clear
static const size_t PREFILL = PCM_SAMPLE_RATE_HZ / 10;  // ~100 ms

static const uint32_t BT_RATE_DEFAULT_HZ = 44100;

inline portMUX_TYPE &mux() {
  static portMUX_TYPE m = portMUX_INITIALIZER_UNLOCKED;
  return m;
}

inline uint8_t *ring() {
  static uint8_t buf[RING_CAP];
  return buf;
}

inline volatile size_t &head() {
  static volatile size_t h = 0;
  return h;
}

inline volatile size_t &tail() {
  static volatile size_t t = 0;
  return t;
}

inline bool &primed() {
  static bool p = false;
  return p;
}

inline uint32_t &btRateHz() {
  static uint32_t r = BT_RATE_DEFAULT_HZ;
  return r;
}

inline void setBtRateHz(uint32_t hz) {
  if (hz >= 8000 && hz <= 48000) {
    btRateHz() = hz;
  }
}

inline uint32_t &phase() {
  static uint32_t p = 0;
  return p;
}
inline int32_t &sum() {
  static int32_t s = 0;
  return s;
}
inline uint32_t &count() {
  static uint32_t c = 0;
  return c;
}

inline size_t filledLocked() {
  return (head() - tail()) & RING_MASK;
}

inline size_t available() {
  portENTER_CRITICAL(&mux());
  const size_t n = filledLocked();
  portEXIT_CRITICAL(&mux());
  return n;
}

inline void clear() {
  portENTER_CRITICAL(&mux());
  head() = 0;
  tail() = 0;
  primed() = false;
  portEXIT_CRITICAL(&mux());
  phase() = 0;
  sum() = 0;
  count() = 0;
}

// Append up to n bytes under one lock (drops newest if full)
inline void pushBulk(const uint8_t *src, size_t n) {
  if (!src || n == 0) {
    return;
  }
  portENTER_CRITICAL(&mux());
  size_t h = head();
  size_t t = tail();
  for (size_t i = 0; i < n; i++) {
    const size_t next = (h + 1) & RING_MASK;
    if (next == t) {
      break;  // full
    }
    ring()[h] = src[i];
    h = next;
  }
  head() = h;
  if (!primed() && filledLocked() >= PREFILL) {
    primed() = true;
  }
  portEXIT_CRITICAL(&mux());
}

inline uint8_t nextSample() {
  portENTER_CRITICAL(&mux());
  if (!primed()) {
    portEXIT_CRITICAL(&mux());
    return 128;
  }
  const size_t t = tail();
  if (t == head()) {
    // Brief underrun: silence only — do not drop primed (avoids ~100ms mute)
    portEXIT_CRITICAL(&mux());
    return 128;
  }
  const uint8_t s = ring()[t];
  tail() = (t + 1) & RING_MASK;
  portEXIT_CRITICAL(&mux());
  return s;
}

// Convert A2DP packet (int16 interleaved stereo) → ring @ PCM_SAMPLE_RATE_HZ
inline void ingestA2dp(const uint8_t *data, uint32_t length) {
  if (!data || length < 4) {
    return;
  }

  const int16_t *samples = reinterpret_cast<const int16_t *>(data);
  const uint32_t nFrames = length / 4;
  const uint32_t src = btRateHz();
  const uint32_t dst = PCM_SAMPLE_RATE_HZ;
  if (src == 0) {
    return;
  }

  // Local chunk then one bulk push (keeps BT task out of per-sample locks)
  uint8_t tmp[256];
  size_t nTmp = 0;

  for (uint32_t i = 0; i < nFrames; i++) {
    const int32_t mono =
        (int32_t(samples[2 * i]) + int32_t(samples[2 * i + 1])) / 2;
    sum() += mono;
    count()++;

    phase() += dst;
    while (phase() >= src) {
      phase() -= src;
      const int32_t avg = (count() > 0) ? (sum() / int32_t(count())) : 0;
      int v = (avg / 256) + 128;
      if (v < 0) {
        v = 0;
      } else if (v > 255) {
        v = 255;
      }
      tmp[nTmp++] = (uint8_t)v;
      sum() = 0;
      count() = 0;
      if (nTmp >= sizeof(tmp)) {
        pushBulk(tmp, nTmp);
        nTmp = 0;
      }
    }
  }
  if (nTmp > 0) {
    pushBulk(tmp, nTmp);
  }
}

}  // namespace BtPcm
