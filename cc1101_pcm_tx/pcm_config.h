#pragma once
#include <Arduino.h>

// Set to 1 for full Serial tuning (bw Hz, audio, dev, cal).
// Set to 0 for simple mode: presets on mode change; NFM bw = pmr|ham only.
#ifndef RF_DEBUG
#define RF_DEBUG 0
#endif

static const uint8_t RF_MODE_AM  = 0;
static const uint8_t RF_MODE_FM  = 1;  // wide soft-FM (SDR)
static const uint8_t RF_MODE_NFM = 2;  // narrow FM (radios / HTs)

#ifndef RF_MODE
#define RF_MODE RF_MODE_NFM  // boot: NFM (Ham 25 kHz)
#endif

static const uint32_t PCM_SAMPLE_RATE_HZ = 44100;
static const char *BT_DEVICE_NAME = "CC1101-TX";

// Default TX power 1..10 (10 ≈ PATABLE 0xC0 / max on many 433 MHz modules)
static const uint8_t RF_POWER_LEVEL_DEFAULT = 10;

// Boot TX frequency (Hz)
static const uint32_t RF_TARGET_HZ = 430600000UL;  // 430.600 MHz
static const int32_t RF_CRYSTAL_CORR_HZ = 14000;

// --- Mode presets (applied on `mode am|fm|nfm`) ---
static const uint32_t PRESET_FM_BW_HZ = 200000;   // wide FM occupied
static const uint32_t PRESET_FM_AUDIO_HZ = 20000;
static const uint32_t PRESET_AM_BW_HZ = 9000;     // DSB occupied ≈ 9 kHz
static const uint32_t PRESET_AM_AUDIO_HZ = 4500;

// NFM channel presets (non-debug `bw pmr|ham`)
static const uint32_t PRESET_NFM_PMR_BW_HZ = 12500;
static const uint32_t PRESET_NFM_PMR_DEV_HZ = 2500;   // ±2.5 kHz
static const uint32_t PRESET_NFM_HAM_BW_HZ = 25000;
static const uint32_t PRESET_NFM_HAM_DEV_HZ = 5000;   // ±5 kHz

// Boot / wide-FM cal defaults
static const uint32_t RF_BANDWIDTH_HZ_SET = PRESET_NFM_HAM_BW_HZ;
static const uint32_t RF_BANDWIDTH_PAD_HZ = 0;
static const uint32_t RF_AUDIO_BW_HZ = 3000;
static const float FM_DEV_CAL = 1.02f;  // wide FM path

// Wide FM (mode fm): keep bass cleaner on soft-FM / 8-bit PCM
static const float FM_DC_BLOCK_HZ = 28.0f;   // kill DC, keep musical bass
static const float FM_STEP_SMOOTH_HZ = 9000.0f;  // bridge 8-bit stair-steps
static const float FM_AGC_ATTACK = 0.012f;   // slower → less bass pumping
static const float FM_AGC_RELEASE = 0.00015f;
static const float FM_AGC_FLOOR = 0.18f;
static const float FM_DRIVE = 0.92f;         // leave headroom before soft clip
static const float FM_SOFT_CLIP = 0.85f;     // tanh knee
static const float FM_DITHER_LSB = 0.7f;     // de-quantize FREQ steps

// --- NFM (narrow) voice processing ---
// Speech EQ + compressor (not peak-normalize-to-100% — that overmodulates)
static const uint32_t NFM_HPF_HZ = 250;
static const uint32_t NFM_LPF_HZ = 3200;
static const float NFM_SHELF_HZ = 1600.0f;
static const float NFM_TREBLE = 1.15f;
static const float NFM_SIBILANCE_HZ = 3400.0f;
static const float NFM_CMD_LPF_HZ = 3000.0f;
static const int32_t NFM_MAX_LSB_STEP = 2;
static const float NFM_CHAN_DEV_CAL = 0.80f;
// Compressor: aim ~48% Δf average, soft-limit peaks ~70%
static const float NFM_COMP_TARGET = 0.48f;
static const float NFM_COMP_FLOOR = 0.04f;
static const float NFM_COMP_MAX_GAIN = 5.0f;
static const float NFM_COMP_ATTACK = 0.04f;
static const float NFM_COMP_RELEASE = 0.0012f;
static const float NFM_PEAK_CEIL = 0.70f;
static const float NFM_SOFT_CLIP = 0.82f;

// AM voice EQ
static const float AM_HPF_HZ = 100.0f;
static const float AM_PRESENCE_HZ = 2800.0f;
static const float AM_TREBLE = 1.45f;

inline uint8_t &rfMode() {
  static uint8_t v = (uint8_t)RF_MODE;
  return v;
}
inline uint32_t &rfTargetHz() {
  static uint32_t v = RF_TARGET_HZ;
  return v;
}
inline uint32_t &rfBandwidthHzSet() {
  static uint32_t v = RF_BANDWIDTH_HZ_SET;
  return v;
}
inline uint32_t &rfAudioBwHz() {
  static uint32_t v = RF_AUDIO_BW_HZ;
  return v;
}
inline float &fmDevCal() {
  static float v = FM_DEV_CAL;
  return v;
}
// Alias used by older wide-FM math
inline float &nfmDevCal() { return fmDevCal(); }

inline float &fmAgcPeak() {
  static float v = 0.25f;
  return v;
}
inline float &nfmAgcPeak() { return fmAgcPeak(); }

inline float &amAgcPeak() {
  static float v = 0.25f;
  return v;
}
inline float &nfmChanAgcPeak() {
  static float v = 0.25f;
  return v;
}
inline uint32_t &amFilterEpoch() {
  static uint32_t v = 0;
  return v;
}
inline volatile bool &rfTxPaused() {
  static volatile bool v = false;
  return v;
}
// Set by rf_tx when it has stopped touching SPI (safe to retune)
inline volatile bool &rfTxParked() {
  static volatile bool v = true;
  return v;
}
inline uint32_t &nfmDevHz() {
  static uint32_t v = PRESET_NFM_HAM_DEV_HZ;
  return v;
}
inline uint8_t &rfPowerLevel() {
  static uint8_t v = RF_POWER_LEVEL_DEFAULT;
  return v;
}

// Map UI power 1..10 → CC1101 PATABLE on-level
inline uint8_t paLevelCode() {
  static const uint8_t tab[10] = {0x03, 0x0E, 0x1D, 0x34, 0x50, 0x60,
                                  0x84, 0xA0, 0xB0, 0xC0};
  uint8_t n = rfPowerLevel();
  if (n < 1) {
    n = 1;
  }
  if (n > 10) {
    n = 10;
  }
  return tab[n - 1];
}

// Legacy name used in a few places
#ifndef PA_LEVEL
#define PA_LEVEL paLevelCode()
#endif

inline uint32_t rfBandwidthHz() {
  return rfBandwidthHzSet() + RF_BANDWIDTH_PAD_HZ;
}

// Apply NFM PMR (12.5 kHz) or Ham (25 kHz) channel profile
inline void applyNfmChannelPreset(bool pmr) {
  if (pmr) {
    rfBandwidthHzSet() = PRESET_NFM_PMR_BW_HZ;
    nfmDevHz() = PRESET_NFM_PMR_DEV_HZ;
    rfAudioBwHz() = 2500;
  } else {
    rfBandwidthHzSet() = PRESET_NFM_HAM_BW_HZ;
    nfmDevHz() = PRESET_NFM_HAM_DEV_HZ;
    rfAudioBwHz() = 3000;
  }
  nfmChanAgcPeak() = 0.2f;
  amFilterEpoch()++;
}

inline void applyModePreset(uint8_t m) {
  amFilterEpoch()++;
  if (m == RF_MODE_AM) {
    rfBandwidthHzSet() = PRESET_AM_BW_HZ;
    rfAudioBwHz() = PRESET_AM_AUDIO_HZ;
  } else if (m == RF_MODE_FM) {
    rfBandwidthHzSet() = PRESET_FM_BW_HZ;
    rfAudioBwHz() = PRESET_FM_AUDIO_HZ;
  } else {
    applyNfmChannelPreset(false);  // default Ham 25 kHz
  }
}

inline void rfRuntimeResetToConfig() {
  rfMode() = (uint8_t)RF_MODE;
  rfTargetHz() = RF_TARGET_HZ;
  rfPowerLevel() = RF_POWER_LEVEL_DEFAULT;
  fmDevCal() = FM_DEV_CAL;
  fmAgcPeak() = 0.25f;
  amAgcPeak() = 0.25f;
  applyModePreset(rfMode());
}
