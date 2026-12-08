//black magic
#pragma once

#include <Arduino.h>
#include <math.h>
#include <SPI.h>
#include "pins.h"
#include "pcm_config.h"


namespace Cc1101 {

enum : uint8_t {
  IOCFG0   = 0x02,
  FIFOTHR  = 0x03,
  PKTLEN   = 0x06,
  PKTCTRL1 = 0x07,
  PKTCTRL0 = 0x08,
  ADDR     = 0x09,
  CHANNR   = 0x0A,
  FSCTRL1  = 0x0B,
  FSCTRL0  = 0x0C,
  FREQ2    = 0x0D,
  FREQ1    = 0x0E,
  FREQ0    = 0x0F,
  MDMCFG4  = 0x10,
  MDMCFG3  = 0x11,
  MDMCFG2  = 0x12,
  MDMCFG1  = 0x13,
  MDMCFG0  = 0x14,
  DEVIATN  = 0x15,
  MCSM2    = 0x16,
  MCSM1    = 0x17,
  MCSM0    = 0x18,
  FOCCFG   = 0x19,
  BSCFG    = 0x1A,
  AGCCTRL2 = 0x1B,
  AGCCTRL1 = 0x1C,
  AGCCTRL0 = 0x1D,
  FREND1   = 0x21,
  FREND0   = 0x22,
  FSCAL3   = 0x23,
  FSCAL2   = 0x24,
  FSCAL1   = 0x25,
  FSCAL0   = 0x26,
  TEST2    = 0x2C,
  TEST1    = 0x2D,
  TEST0    = 0x2E,
  VERSION  = 0x31 | 0xC0,
  MARCSTATE= 0x35 | 0xC0,
};

enum : uint8_t {
  SRES  = 0x30,
  SCAL  = 0x33,
  STX   = 0x35,
  SIDLE = 0x36,
  SFTX  = 0x3B,
};

enum Mode : uint8_t {
  MODE_AM = 0,   
  MODE_NFM = 1,  
};

static const uint8_t WRITE_BURST = 0x40;

// Absolute max PATABLE entry (~+10 dBm @ 433 MHz). Runtime TX uses paLevelCode().
static const uint8_t PA_MAX = 0xC0;

// f_carrier = FREQ * f_xosc / 2^16  (assume 26 MHz crystal)
static const uint32_t F_XOSC_HZ = 26000000UL;

inline uint32_t freqBaseWord() {
  return (uint32_t)(
      ((uint64_t)((int64_t)rfTargetHz() + (int64_t)RF_CRYSTAL_CORR_HZ) * 65536ULL) /
      (uint64_t)F_XOSC_HZ);
}

// Convert Hz → CC1101 FREQ LSBs (≈ F_XOSC/65536 Hz each)
inline int32_t hzToFreqLsb(uint32_t hz) {
  return (int32_t)(((uint64_t)hz * 65536ULL + (F_XOSC_HZ / 2ULL)) / (uint64_t)F_XOSC_HZ);
}

// One-pole LPF helper (bipolar or absolute — state holds last output)
inline float onePoleLpf(float x, float &state, float fc) {
  if (fc < 20.0f) {
    fc = 20.0f;
  }
  const float nyq = float(PCM_SAMPLE_RATE_HZ) * 0.5f - 1.0f;
  if (fc > nyq) {
    fc = nyq;
  }
  const float dt = 1.0f / float(PCM_SAMPLE_RATE_HZ);
  const float rc = 1.0f / (2.0f * 3.14159265f * fc);
  const float a = dt / (rc + dt);
  state += a * (x - state);
  return state;
}

// 2-pole low-pass for wide FM path
inline float audioLpf(float x, float fc) {
  static float y1 = 128.0f;
  static float y2 = 128.0f;
  static uint32_t seenEpoch = 0;
  if (seenEpoch != amFilterEpoch()) {
    seenEpoch = amFilterEpoch();
    y1 = y2 = 128.0f;
  }
  y1 = onePoleLpf(x, y1, fc);
  y2 = onePoleLpf(y1, y2, fc);
  return y2;
}

// Modulating audio Hz used for LPF + Carson (capped so occupied ≈ bw).
// Carson: BW ≈ 2*(Δf + fm). With fm = bw/4 and Δf = bw/4 → BW ≈ bw.
inline uint32_t nfmModFmHz() {
  const uint32_t bw = rfBandwidthHzSet();
  uint32_t fm = rfAudioBwHz();
  const uint32_t fmCap = (bw >= 2000U) ? (bw / 4U) : 500U;
  if (fm > fmCap) {
    fm = fmCap;
  }
  if (fm < 300U) {
    fm = 300U;
  }
  const uint32_t nyq = PCM_SAMPLE_RATE_HZ / 2U;
  if (fm > nyq) {
    fm = nyq;
  }
  return fm;
}

// Peak Δf from Carson: Δf = bw/2 − fm  (then NFM_DEV_CAL).
inline uint32_t nfmDeviationHz() {
  const uint32_t bw = rfBandwidthHzSet();
  if (bw < 2000) {
    return 500;
  }
  const uint32_t half = bw / 2U;
  const uint32_t fm = nfmModFmHz();
  uint32_t df = (half > fm) ? (half - fm) : 500;
  const float hz = float(df) * nfmDevCal();
  if (hz < 400.0f) {
    return 400;
  }
  if (hz > 2000000.0f) {
    return 2000000;
  }
  return (uint32_t)(hz + 0.5f);
}

inline void csLow()  { digitalWrite(PIN_CC1101_CSN, LOW); }
inline void csHigh() { digitalWrite(PIN_CC1101_CSN, HIGH); }

// Keep CS+SPI atomic — preemption mid-transfer corrupts FREQ → RF hash/noise
inline portMUX_TYPE &spiMux() {
  static portMUX_TYPE m = portMUX_INITIALIZER_UNLOCKED;
  return m;
}

inline uint8_t strobe(uint8_t cmd) {
  portENTER_CRITICAL(&spiMux());
  csLow();
  uint8_t s = SPI.transfer(cmd);
  csHigh();
  portEXIT_CRITICAL(&spiMux());
  return s;
}

inline void writeReg(uint8_t addr, uint8_t value) {
  portENTER_CRITICAL(&spiMux());
  csLow();
  SPI.transfer(addr);
  SPI.transfer(value);
  csHigh();
  portEXIT_CRITICAL(&spiMux());
}

inline uint8_t readStatus(uint8_t addr) {
  portENTER_CRITICAL(&spiMux());
  csLow();
  SPI.transfer(addr);
  uint8_t v = SPI.transfer(0);
  csHigh();
  portEXIT_CRITICAL(&spiMux());
  return v;
}

inline void writeBurst(uint8_t addr, const uint8_t *data, size_t len) {
  portENTER_CRITICAL(&spiMux());
  csLow();
  SPI.transfer(addr | WRITE_BURST);
  for (size_t i = 0; i < len; ++i) {
    SPI.transfer(data[i]);
  }
  csHigh();
  portEXIT_CRITICAL(&spiMux());
}

inline void setFreqWord(uint32_t word) {
  uint8_t buf[3] = {
      uint8_t((word >> 16) & 0xFF),
      uint8_t((word >> 8) & 0xFF),
      uint8_t(word & 0xFF),
  };
  writeBurst(FREQ2, buf, 3);
}

inline void reset() {
  csHigh();
  delayMicroseconds(50);
  csLow();
  delayMicroseconds(50);
  csHigh();
  delayMicroseconds(50);
  strobe(SRES);
  delay(1);
}

inline void idle() {
  strobe(SIDLE);
  uint32_t t0 = millis();
  while ((readStatus(MARCSTATE) & 0x1F) != 0x01) {
    if (millis() - t0 > 50) {
      break;
    }
    delayMicroseconds(100);
  }
}

inline bool begin(Mode mode) {
  pinMode(PIN_CC1101_CSN, OUTPUT);
  pinMode(PIN_CC1101_GDO0, OUTPUT);
  digitalWrite(PIN_CC1101_GDO0, HIGH);
  csHigh();

  SPI.begin(PIN_CC1101_SCK, PIN_CC1101_MISO, PIN_CC1101_MOSI, PIN_CC1101_CSN);
  SPI.beginTransaction(SPISettings(8000000, MSBFIRST, SPI_MODE0));

  reset();
  if (readStatus(VERSION) == 0x00 || readStatus(VERSION) == 0xFF) {
    return false;
  }

  writeReg(IOCFG0, 0x0D);
  writeReg(FIFOTHR, 0x47);
  writeReg(PKTLEN, 0xFF);
  writeReg(PKTCTRL1, 0x00);
  writeReg(PKTCTRL0, 0x32);
  writeReg(ADDR, 0x00);
  writeReg(CHANNR, 0x00);
  writeReg(FSCTRL1, 0x06);
  writeReg(FSCTRL0, 0x00);

  setFreqWord(freqBaseWord());

  writeReg(MDMCFG4, 0x8C);
  writeReg(MDMCFG3, 0x22);
  writeReg(MDMCFG1, 0x00);
  writeReg(MDMCFG0, 0xF8);

  writeReg(MDMCFG2, 0x30);
  writeReg(DEVIATN, 0x47);

  const uint8_t pa[2] = {0x00, paLevelCode()};  // OOK off / on
  writeBurst(0x3E, pa, 2);
  writeReg(FREND0, 0x11);
  (void)mode;

  writeReg(MCSM2, 0x07);
  writeReg(MCSM1, 0x00);
  writeReg(MCSM0, 0x18);

  writeReg(FOCCFG, 0x1D);
  writeReg(BSCFG, 0x1C);
  writeReg(AGCCTRL2, 0xC7);
  writeReg(AGCCTRL1, 0x00);
  writeReg(AGCCTRL0, 0xB0);
  writeReg(FREND1, 0xB6);
  writeReg(FSCAL3, 0xEA);
  writeReg(FSCAL2, 0x2A);
  writeReg(FSCAL1, 0x00);
  writeReg(FSCAL0, 0x1F);
  writeReg(TEST2, 0x81);
  writeReg(TEST1, 0x35);
  writeReg(TEST0, 0x09);

  idle();
  strobe(SCAL);
  delayMicroseconds(800);
  idle();
  return true;
}

// Re-enter TX if the synth dropped out (looks like hash on the SDR)
inline void ensureTx() {
  digitalWrite(PIN_CC1101_GDO0, HIGH);
  const uint8_t st = readStatus(MARCSTATE) & 0x1F;
  // 0x13=TX, 0x14=RXTX_SETTLING, 0x15=TXRX_SETTLING
  if (st == 0x13 || st == 0x14 || st == 0x15) {
    return;
  }
  if (st != 0x01) {
    idle();
  }
  strobe(STX);
}

inline void startContinuousTx() {
  digitalWrite(PIN_CC1101_GDO0, HIGH);
  idle();
  strobe(SFTX);
  strobe(STX);
  delayMicroseconds(200);
  ensureTx();
}

inline int32_t &nfmCurDelta() {
  static int32_t d = 0;
  return d;
}

inline void modulateFm(uint8_t sample) {
  static float dcLp = 128.0f;
  static float stepLp = 0.0f;
  static int32_t lastWritten = 0x7FFFFFFF;
  static uint32_t dither = 0xA5F0C3u;
  static uint32_t seenEpoch = 0;

  if (seenEpoch != amFilterEpoch()) {
    seenEpoch = amFilterEpoch();
    dcLp = 128.0f;
    stepLp = 0.0f;
    nfmCurDelta() = 0;
    lastWritten = 0x7FFFFFFF;
    fmAgcPeak() = 0.25f;
  }

  // Bandwidth LPF, then DC-block (DC eats deviation headroom → muddy lows)
  float x = audioLpf(float(sample), float(nfmModFmHz()));
  x -= onePoleLpf(x, dcLp, FM_DC_BLOCK_HZ);
  x *= (1.0f / 128.0f);

  // Soften 8-bit amplitude stairs (worst on slow bass notes)
  x = onePoleLpf(x, stepLp, FM_STEP_SMOOTH_HZ);

  float ax = x >= 0.0f ? x : -x;
  float &peak = fmAgcPeak();
  if (ax > peak) {
    peak += FM_AGC_ATTACK * (ax - peak);
  } else {
    peak += FM_AGC_RELEASE * (ax - peak);
  }
  if (peak < FM_AGC_FLOOR) {
    peak = FM_AGC_FLOOR;
  }

  float y = (x / peak) * FM_DRIVE;
  // Soft knee — hard clip made bass rasp
  y = tanhf(y * FM_SOFT_CLIP) / tanhf(FM_SOFT_CLIP);
  if (y > 1.0f) {
    y = 1.0f;
  } else if (y < -1.0f) {
    y = -1.0f;
  }

  const float devLsb = float(hzToFreqLsb(nfmDeviationHz()));
  // TPDF dither before integer FREQ quantize (helps low notes)
  dither = dither * 1664525u + 1013904223u;
  const float d1 = (float(dither & 0xFFFFu) / 65535.0f) - 0.5f;
  dither = dither * 1664525u + 1013904223u;
  const float d2 = (float(dither & 0xFFFFu) / 65535.0f) - 0.5f;
  const float targetF = y * devLsb + (d1 + d2) * FM_DITHER_LSB;
  int32_t target = (int32_t)(targetF + (targetF >= 0.0f ? 0.5f : -0.5f));
  const int32_t lim = (int32_t)(devLsb + 0.5f);
  if (target > lim) {
    target = lim;
  } else if (target < -lim) {
    target = -lim;
  }

  nfmCurDelta() = target;
  if (target != lastWritten) {
    lastWritten = target;
    setFreqWord(uint32_t(int32_t(freqBaseWord()) + target));
  }
}

// Narrow FM — compressor keeps Δf steady across BT volume
inline void modulateNfm(uint8_t sample) {
  static float hpLp = 0.0f;
  static float lp1 = 0.0f;
  static float sibLp = 0.0f;
  static float shelfLp = 0.0f;
  static float cmdLp = 0.0f;
  static int32_t lastWritten = 0x7FFFFFFF;
  static uint32_t seenEpoch = 0;

  if (seenEpoch != amFilterEpoch()) {
    seenEpoch = amFilterEpoch();
    hpLp = lp1 = sibLp = shelfLp = cmdLp = 0.0f;
    nfmChanAgcPeak() = 0.25f;
    nfmCurDelta() = 0;
    lastWritten = 0x7FFFFFFF;
  }

  float c = float(sample) - 128.0f;
  c -= onePoleLpf(c, hpLp, float(NFM_HPF_HZ));
  c = onePoleLpf(c, lp1, float(NFM_LPF_HZ));
  c *= (1.0f / 128.0f);

  // Envelope follower
  float ax = c >= 0.0f ? c : -c;
  float &env = nfmChanAgcPeak();
  if (ax > env) {
    env += NFM_COMP_ATTACK * (ax - env);
  } else {
    env += NFM_COMP_RELEASE * (ax - env);
  }

  // Makeup toward target loudness (quiet BT still audible; loud BT not full-scale)
  float level = env;
  if (level < NFM_COMP_FLOOR) {
    level = NFM_COMP_FLOOR;
  }
  float gain = NFM_COMP_TARGET / level;
  if (gain > NFM_COMP_MAX_GAIN) {
    gain = NFM_COMP_MAX_GAIN;
  }
  float y = c * gain;

  // Presence shelf
  const float body = onePoleLpf(y, shelfLp, NFM_SHELF_HZ);
  y = body + NFM_TREBLE * (y - body);
  const float dull = onePoleLpf(y, sibLp, NFM_SIBILANCE_HZ);
  y = 0.65f * y + 0.35f * dull;

  // Soft peak ceiling — never ride 100% Δf
  y = tanhf(y * (NFM_SOFT_CLIP / NFM_PEAK_CEIL)) * NFM_PEAK_CEIL;
  if (y > NFM_PEAK_CEIL) {
    y = NFM_PEAK_CEIL;
  } else if (y < -NFM_PEAK_CEIL) {
    y = -NFM_PEAK_CEIL;
  }

  const float devLsb =
      float(hzToFreqLsb((uint32_t)(float(nfmDevHz()) * NFM_CHAN_DEV_CAL + 0.5f)));
  cmdLp = onePoleLpf(y * devLsb, cmdLp, NFM_CMD_LPF_HZ);
  int32_t target = (int32_t)(cmdLp + (cmdLp >= 0.0f ? 0.5f : -0.5f));
  const int32_t lim = (int32_t)(devLsb * NFM_PEAK_CEIL + 0.5f);
  if (target > lim) {
    target = lim;
  } else if (target < -lim) {
    target = -lim;
  }

  nfmCurDelta() = target;
  if (target != lastWritten) {
    lastWritten = target;
    setFreqWord(uint32_t(int32_t(freqBaseWord()) + target));
  }
}

inline uint32_t amAudioFcHz() {
  // DSB-AM occupied ≈ 2*fc. Driven only by `bw` (up to Nyquist).
  // `audio` is NFM-oriented; do not let it freeze AM when bw is large.
  uint32_t fc = rfBandwidthHzSet() / 2U;
  const uint32_t nyq = PCM_SAMPLE_RATE_HZ / 2U;
  if (fc > nyq) {
    fc = nyq;
  }
  if (fc < 300U) {
    fc = 300U;
  }
  return fc;
}

// Map 0..255 → PATABLE with full code resolution (zippering was from 8 steps)
inline uint8_t amPaCode(uint8_t amp) {
  return (uint8_t)(((uint16_t)amp * (uint16_t)paLevelCode() + 127U) / 255U);
}

inline void modulateAm(uint8_t sample) {
  static float hpLp = 0.0f;
  static float presenceLp = 0.0f;
  static float amLp1 = 0.0f, amLp2 = 0.0f, amLp3 = 0.0f, amLp4 = 0.0f;
  static float ampLp = 128.0f;
  static uint32_t seenEpoch = 0;

  if (seenEpoch != amFilterEpoch()) {
    seenEpoch = amFilterEpoch();
    hpLp = presenceLp = 0.0f;
    amLp1 = amLp2 = amLp3 = amLp4 = 0.0f;
    ampLp = 128.0f;
    amAgcPeak() = 0.25f;
  }

  const float fc = float(amAudioFcHz());
  float c = float(sample) - 128.0f;

  // Mild de-boom
  c -= onePoleLpf(c, hpLp, AM_HPF_HZ);

  // Mild presence (before occupied LPF)
  const float body = onePoleLpf(c, presenceLp, AM_PRESENCE_HZ);
  c = body + AM_TREBLE * (c - body);

  // Occupied-BW LPF — this is what `bw` controls (4-pole)
  c = onePoleLpf(c, amLp1, fc);
  c = onePoleLpf(c, amLp2, fc);
  c = onePoleLpf(c, amLp3, fc);
  c = onePoleLpf(c, amLp4, fc);

  // Gentle AGC
  float ax = (c >= 0.0f ? c : -c) / 128.0f;
  float &peakEnv = amAgcPeak();
  if (ax > peakEnv) {
    peakEnv += 0.04f * (ax - peakEnv);
  } else {
    peakEnv += 0.0003f * (ax - peakEnv);
  }
  if (peakEnv < 0.1f) {
    peakEnv = 0.1f;
  }
  float y = (c / 128.0f) / peakEnv;
  y = tanhf(y * 0.85f);

  // Anti-zipper on the envelope at `fc` (tracks bw — old fixed slew masked bw at ~3.5 kHz)
  const float targetAmp = y * 120.0f + 128.0f;  // leave a little headroom
  ampLp = onePoleLpf(targetAmp, ampLp, fc);
  const uint8_t shaped =
      (uint8_t)constrain((int)(ampLp + 0.5f), 0, 255);

  const uint8_t pa[2] = {0x00, amPaCode(shaped)};
  writeBurst(0x3E, pa, 2);
}

inline void restorePaMax() {
  // AM modulation rewrites PATABLE every sample; FM needs PA restored.
  const uint8_t pa[2] = {0x00, paLevelCode()};
  writeBurst(0x3E, pa, 2);
  writeReg(FREND0, 0x11);
}

// Big frequency / mode jumps need idle + SCAL or the synth stays unlocked (no TX).
inline void applyRuntimeFreq() {
  nfmCurDelta() = 0;
  idle();
  setFreqWord(freqBaseWord());
  restorePaMax();
  strobe(SCAL);
  uint32_t t0 = millis();
  while ((readStatus(MARCSTATE) & 0x1F) == 0x08) {  // CALIBRATE
    if (millis() - t0 > 50) {
      break;
    }
    delayMicroseconds(100);
  }
  idle();
  startContinuousTx();
}

inline void stopTx() { idle(); }

}  // namespace Cc1101
