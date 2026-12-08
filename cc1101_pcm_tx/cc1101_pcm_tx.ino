#include "esp_bt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "BluetoothA2DPSink.h"

#include "pins.h"
#include "pcm_config.h"
#include "bt_pcm.h"
#include "cc1101.h"

static BluetoothA2DPSink a2dp_sink;

static void onBtAudio(const uint8_t *data, uint32_t length) {
  BtPcm::ingestA2dp(data, length);
}

static void onBtSampleRate(uint16_t rate) {
  BtPcm::setBtRateHz(rate);
}

static void onBtConnection(esp_a2d_connection_state_t state, void *) {
  if (state == ESP_A2D_CONNECTION_STATE_CONNECTED) {
    Serial.println(F("BT: connected"));
    BtPcm::setBtRateHz(a2dp_sink.sample_rate());
    BtPcm::clear();
  } else if (state == ESP_A2D_CONNECTION_STATE_DISCONNECTED) {
    Serial.println(F("BT: disconnected"));
    BtPcm::clear();
  }
}

static const char *modeName(uint8_t m) {
  if (m == RF_MODE_AM) {
    return "AM";
  }
  if (m == RF_MODE_NFM) {
    return "NFM";
  }
  return "FM";
}

static const char *nfmChannelName() {
  if (rfBandwidthHzSet() <= PRESET_NFM_PMR_BW_HZ) {
    return "PMR";
  }
  return "Ham";
}

static void printFreqMHz() {
  const uint32_t hz = rfTargetHz();
  Serial.print(hz / 1000000UL);
  Serial.print('.');
  const uint32_t khz = (hz / 1000UL) % 1000UL;
  if (khz < 100) {
    Serial.print('0');
  }
  if (khz < 10) {
    Serial.print('0');
  }
  Serial.print(khz);
  Serial.println(F(" MHz"));
}

static void printBandwidthSimple() {
  if (rfMode() == RF_MODE_NFM) {
    Serial.print(rfBandwidthHzSet() / 1000UL);
    Serial.print('.');
    Serial.print((rfBandwidthHzSet() / 100UL) % 10UL);
    Serial.print(F(" kHz ("));
    Serial.print(nfmChannelName());
    Serial.println(F(")"));
  } else if (rfMode() == RF_MODE_AM) {
    Serial.print(rfBandwidthHzSet() / 1000UL);
    Serial.println(F(" kHz"));
  } else {
    Serial.print(rfBandwidthHzSet() / 1000UL);
    Serial.println(F(" kHz"));
  }
}

static void printRfStatus() {
#if RF_DEBUG
  Serial.println(F("--- RF ---"));
  Serial.print(F("mode                = "));
  Serial.println(modeName(rfMode()));
  Serial.println(F("RF_DEBUG            = on"));
  Serial.print(F("RF_TARGET_HZ        = "));
  Serial.println(rfTargetHz());
  Serial.print(F("RF_BANDWIDTH_HZ_SET = "));
  Serial.print(rfBandwidthHzSet());
  if (rfMode() == RF_MODE_NFM) {
    Serial.print(F(" ("));
    Serial.print(nfmChannelName());
    Serial.print(F(")"));
  }
  Serial.println();
  if (rfMode() == RF_MODE_AM) {
    Serial.print(F("AM LPF / occupied  = "));
    Serial.print(Cc1101::amAudioFcHz());
    Serial.print(F(" Hz → ≈ "));
    Serial.print(2UL * Cc1101::amAudioFcHz());
    Serial.println(F(" Hz DSB"));
  } else if (rfMode() == RF_MODE_NFM) {
    Serial.print(F("NFM peak Δf         = ±"));
    Serial.print(nfmDevHz());
    Serial.println(F(" Hz"));
  } else {
    Serial.print(F("FM peak Δf (req)    = "));
    Serial.print(Cc1101::nfmDeviationHz());
    Serial.println(F(" Hz"));
  }
  Serial.print(F("RF_AUDIO_BW_HZ      = "));
  Serial.println(rfAudioBwHz());
  Serial.print(F("power               = "));
  Serial.print(rfPowerLevel());
  Serial.print(F("/10 (PATABLE 0x"));
  Serial.print(paLevelCode(), HEX);
  Serial.println(F(")"));
  Serial.print(F("BT name             = "));
  Serial.println(BT_DEVICE_NAME);
  Serial.println(
      F("cmds: mode am|fm|nfm | freq <Hz> | bw <Hz|pmr|ham> | audio <Hz> | dev <Hz> | power <1-10> | cal <x> | reset | help"));
#else
  Serial.print(F("mode       = "));
  Serial.println(modeName(rfMode()));
  Serial.print(F("frequency  = "));
  printFreqMHz();
  Serial.print(F("bandwidth  = "));
  printBandwidthSimple();
  Serial.print(F("power      = "));
  Serial.print(rfPowerLevel());
  Serial.println(F("/10"));
  Serial.print(F("bt name    = "));
  Serial.println(BT_DEVICE_NAME);
  Serial.println(
      F("cmds: mode am|fm|nfm | freq <Hz> | bw pmr|ham | power <1-10> | reset | help"));
#endif
}

static void waitRfParked() {
  rfTxPaused() = true;
  const uint32_t t0 = millis();
  while (!rfTxParked() && (millis() - t0) < 80) {
    delay(1);
  }
  delay(1);
}

static void resumeRf() {
  rfTxPaused() = false;
}

static void radioRetune() {
  waitRfParked();
  Cc1101::applyRuntimeFreq();
  resumeRf();
}

static void selectMode(uint8_t m) {
  waitRfParked();
  rfMode() = m;
  applyModePreset(m);
  fmAgcPeak() = 0.25f;
  nfmChanAgcPeak() = 0.2f;
  Cc1101::nfmCurDelta() = 0;
  Cc1101::applyRuntimeFreq();
  resumeRf();
#if RF_DEBUG
  Serial.print(F("ok mode="));
  Serial.println(modeName(m));
  if (m == RF_MODE_AM) {
    Serial.println(F("preset: AM 9 kHz occupied"));
  } else if (m == RF_MODE_FM) {
    Serial.println(F("preset: FM 200 kHz occupied"));
  } else {
    Serial.print(F("preset: NFM "));
    Serial.print(nfmChannelName());
    Serial.print(F(" "));
    Serial.print(rfBandwidthHzSet());
    Serial.print(F(" Hz, ±"));
    Serial.print(nfmDevHz());
    Serial.println(F(" Hz"));
  }
#else
  printRfStatus();
#endif
}

static void handleSerialLine(char *line) {
  while (*line == ' ' || *line == '\t') {
    line++;
  }
  if (*line == '\0') {
    return;
  }

  char *cmd = strtok(line, " \t");
  char *arg = strtok(nullptr, " \t");
  if (!cmd) {
    return;
  }

  if (!strcasecmp(cmd, "help") || !strcmp(cmd, "?")) {
    printRfStatus();
    return;
  }
  if (!strcasecmp(cmd, "reset")) {
    waitRfParked();
    rfRuntimeResetToConfig();
    Cc1101::applyRuntimeFreq();
    resumeRf();
    Serial.println(F("reset to defaults + mode preset"));
    printRfStatus();
    return;
  }

  if (!strcasecmp(cmd, "mode")) {
    if (!arg) {
      Serial.println(F("err: mode am|fm|nfm"));
      return;
    }
    if (!strcasecmp(arg, "am")) {
      selectMode(RF_MODE_AM);
    } else if (!strcasecmp(arg, "fm") || !strcasecmp(arg, "wfm")) {
      selectMode(RF_MODE_FM);
    } else if (!strcasecmp(arg, "nfm") || !strcasecmp(arg, "ht") ||
               !strcasecmp(arg, "ham")) {
      // `ham` as mode alias → NFM with Ham channel (applyModePreset default)
      selectMode(RF_MODE_NFM);
      if (!strcasecmp(arg, "ham")) {
        applyNfmChannelPreset(false);
        radioRetune();
      }
    } else {
      Serial.println(F("err: mode am|fm|nfm"));
    }
    return;
  }

  if (!strcasecmp(cmd, "bw")) {
    if (!arg) {
#if RF_DEBUG
      Serial.println(F("err: bw <Hz> | bw pmr|ham"));
#else
      Serial.println(F("err: bw pmr|ham  (NFM only)"));
#endif
      return;
    }

    // NFM channel names (always allowed in NFM)
    if (!strcasecmp(arg, "pmr") || !strcasecmp(arg, "12.5") ||
        !strcasecmp(arg, "12500")) {
      if (rfMode() != RF_MODE_NFM) {
        Serial.println(F("err: pmr/ham only in NFM mode"));
        return;
      }
      applyNfmChannelPreset(true);
      radioRetune();
#if RF_DEBUG
      Serial.println(F("ok NFM channel=PMR 12.5 kHz ±2.5 kHz"));
#else
      printRfStatus();
#endif
      return;
    }
    if (!strcasecmp(arg, "ham") || !strcasecmp(arg, "25") ||
        !strcasecmp(arg, "25000")) {
      if (rfMode() != RF_MODE_NFM) {
        Serial.println(F("err: pmr/ham only in NFM mode"));
        return;
      }
      applyNfmChannelPreset(false);
      radioRetune();
#if RF_DEBUG
      Serial.println(F("ok NFM channel=Ham 25 kHz ±5 kHz"));
#else
      printRfStatus();
#endif
      return;
    }

#if !RF_DEBUG
    Serial.println(F("err: bw pmr|ham only (enable RF_DEBUG for Hz)"));
    return;
#else
    char *end = nullptr;
    const unsigned long v = strtoul(arg, &end, 10);
    if (end == arg || v < 1000UL || v > 2000000UL) {
      Serial.println(F("err: bw out of range"));
      return;
    }
    rfBandwidthHzSet() = (uint32_t)v;
    amFilterEpoch()++;
    Serial.print(F("ok RF_BANDWIDTH_HZ_SET="));
    Serial.println(rfBandwidthHzSet());
    return;
#endif
  }

  if (!strcasecmp(cmd, "power") || !strcasecmp(cmd, "pwr") ||
      !strcasecmp(cmd, "pa")) {
    if (!arg) {
      Serial.println(F("err: power <1-10>"));
      return;
    }
    char *endP = nullptr;
    const unsigned long pv = strtoul(arg, &endP, 10);
    if (endP == arg || pv < 1UL || pv > 10UL) {
      Serial.println(F("err: power out of range (1..10)"));
      return;
    }
    rfPowerLevel() = (uint8_t)pv;
    waitRfParked();
    Cc1101::restorePaMax();
    Cc1101::ensureTx();
    resumeRf();
#if RF_DEBUG
    Serial.print(F("ok power="));
    Serial.print(rfPowerLevel());
    Serial.print(F("/10 PATABLE 0x"));
    Serial.println(paLevelCode(), HEX);
#else
    Serial.print(F("ok power="));
    Serial.print(rfPowerLevel());
    Serial.println(F("/10"));
#endif
    return;
  }

#if RF_DEBUG
  if (!strcasecmp(cmd, "cal")) {
    if (!arg) {
      Serial.println(F("err: cal <factor>"));
      return;
    }
    char *end = nullptr;
    const float f = strtof(arg, &end);
    if (end == arg || f < 0.5f || f > 8.0f) {
      Serial.println(F("err: cal out of range (0.5..8)"));
      return;
    }
    fmDevCal() = f;
    Serial.print(F("ok FM_DEV_CAL="));
    Serial.println(fmDevCal(), 3);
    return;
  }

  if (!strcasecmp(cmd, "dev")) {
    if (!arg) {
      Serial.println(F("err: dev <Hz>"));
      return;
    }
    char *end = nullptr;
    const unsigned long v = strtoul(arg, &end, 10);
    if (end == arg || v < 500UL || v > 25000UL) {
      Serial.println(F("err: dev out of range (500..25000)"));
      return;
    }
    nfmDevHz() = (uint32_t)v;
    Serial.print(F("ok NFM peak Δf=±"));
    Serial.print(nfmDevHz());
    Serial.println(F(" Hz"));
    return;
  }

  if (!strcasecmp(cmd, "audio")) {
    if (!arg) {
      Serial.println(F("err: audio <Hz>"));
      return;
    }
    char *end = nullptr;
    const unsigned long v = strtoul(arg, &end, 10);
    const unsigned long audioMax = PCM_SAMPLE_RATE_HZ / 2UL;
    if (end == arg || v < 100UL || v > audioMax) {
      Serial.println(F("err: audio out of range"));
      return;
    }
    rfAudioBwHz() = (uint32_t)v;
    amFilterEpoch()++;
    Serial.print(F("ok RF_AUDIO_BW_HZ="));
    Serial.println(rfAudioBwHz());
    return;
  }
#endif

  if (!strcasecmp(cmd, "audio") || !strcasecmp(cmd, "dev") ||
      !strcasecmp(cmd, "cal")) {
    Serial.println(F("err: enable RF_DEBUG in pcm_config.h"));
    return;
  }

  if (!arg) {
    Serial.println(F("err: need value (or use reset/help)"));
    return;
  }

  char *end = nullptr;
  const unsigned long v = strtoul(arg, &end, 10);
  if (end == arg) {
    Serial.println(F("err: bad number"));
    return;
  }

  if (!strcasecmp(cmd, "freq")) {
    const bool okBand =
        (v >= 300000000UL && v <= 348000000UL) ||
        (v >= 387000000UL && v <= 464000000UL) ||
        (v >= 779000000UL && v <= 928000000UL);
    if (!okBand) {
      Serial.println(F("err: freq outside CC1101 bands (300-348 / 387-464 / 779-928 MHz)"));
      return;
    }
    rfTargetHz() = (uint32_t)v;
    radioRetune();
    Serial.print(F("ok RF_TARGET_HZ="));
    Serial.println(rfTargetHz());
    return;
  }

  Serial.println(F("err: unknown cmd (help)"));
}

static void pollSerial() {
  static char buf[64];
  static size_t n = 0;
  while (Serial.available() > 0) {
    const char c = (char)Serial.read();
    if (c == '\r') {
      continue;
    }
    if (c == '\n') {
      buf[n] = '\0';
      handleSerialLine(buf);
      n = 0;
      continue;
    }
    if (n + 1 < sizeof(buf)) {
      buf[n++] = c;
    }
  }
}

static void rfTxTask(void *) {
  uint32_t epochUs = micros();
  uint32_t sampleIndex = 0;
  uint32_t lastEnsureMs = 0;
  uint32_t yieldCounter = 0;

  for (;;) {
    if (rfTxPaused()) {
      rfTxParked() = true;
      vTaskDelay(1);
      epochUs = micros();
      sampleIndex = 0;
      continue;
    }
    rfTxParked() = false;

    const uint8_t s = BtPcm::nextSample();
    if (rfMode() == RF_MODE_AM) {
      Cc1101::modulateAm(s);
    } else if (rfMode() == RF_MODE_NFM) {
      Cc1101::modulateNfm(s);
    } else {
      Cc1101::modulateFm(s);
    }

    // Re-STX if synth dropped (unlocked = hash on the SDR)
    const uint32_t nowMs = millis();
    if (nowMs - lastEnsureMs >= 500) {
      lastEnsureMs = nowMs;
      Cc1101::ensureTx();
    }

    sampleIndex++;
    yieldCounter++;
    // Same priority as loop — must yield or Serial never runs
    if ((yieldCounter & 15u) == 0u) {
      vTaskDelay(0);
    }

    const uint32_t due =
        epochUs + (uint32_t)((uint64_t)sampleIndex * 1000000ULL / PCM_SAMPLE_RATE_HZ);
    for (;;) {
      const int32_t slack = (int32_t)(due - micros());
      if (slack <= 0) {
        break;
      }
      if (slack > 50) {
        vTaskDelay(0);
      }
    }

    const int32_t late = (int32_t)(micros() - due);
    if (late > 2000) {
      epochUs = micros();
      sampleIndex = 0;
      vTaskDelay(0);
    } else if (sampleIndex >= PCM_SAMPLE_RATE_HZ) {
      epochUs += 1000000UL;
      sampleIndex -= PCM_SAMPLE_RATE_HZ;
    }
  }
}

static void serialCmdTask(void *) {
  for (;;) {
    pollSerial();
    vTaskDelay(1);  // ~1 ms — responsive without burning CPU
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);

  esp_bt_controller_mem_release(ESP_BT_MODE_BLE);

  rfRuntimeResetToConfig();  // NFM + Ham 25 kHz + RF_TARGET_HZ (430.600 MHz)

  const Cc1101::Mode mode =
      (rfMode() == RF_MODE_AM) ? Cc1101::MODE_AM : Cc1101::MODE_NFM;

  if (!Cc1101::begin(mode)) {
    Serial.println(F("CC1101 init failed — check wiring / 3.3V"));
    while (true) {
      delay(1000);
    }
  }

  Cc1101::startContinuousTx();
  Cc1101::ensureTx();

  a2dp_sink.set_task_priority(configMAX_PRIORITIES - 3);
  a2dp_sink.set_event_stack_size(8192);
  a2dp_sink.set_task_core(0);
  a2dp_sink.set_auto_reconnect(true);
  a2dp_sink.set_stream_reader(onBtAudio, false);
  a2dp_sink.set_on_connection_state_changed(onBtConnection);
  a2dp_sink.set_sample_rate_callback(onBtSampleRate);
  a2dp_sink.start(BT_DEVICE_NAME);

  rfTxPaused() = false;
  rfTxParked() = false;
  // SPI critical sections protect FREQ writes; keep RF at loop priority
  xTaskCreatePinnedToCore(rfTxTask, "rf_tx", 6144, nullptr, 1, nullptr, 1);
  // Above RF so Serial always responds even when TX is busy
  xTaskCreatePinnedToCore(serialCmdTask, "serial", 4096, nullptr, 3, nullptr, 1);

  printRfStatus();
}

void loop() {
  delay(1000);
}
