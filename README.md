# CC1101 Broadcast BT

An ESP32 sketch that takes audio from your phone over **Bluetooth** and retransmits it on a [CC1101](https://www.ti.com/product/CC1101) as a live **narrow-FM, wide-FM, or AM** carrier. Tune a radio or an RTL-SDR to the same frequency and you hear what the phone is playing.

The CC1101 is a packet radio, so the audio is applied in software: FM moves the carrier frequency on each sample, AM changes transmit power. Speech is clear. Music is listenable, with an 8-bit path and a narrow channel in the default mode.

You need the original **ESP32** (the module with Bluetooth Classic). ESP32-S2, S3, C3, and C6 cannot run this sketch.

## What you need

- ESP32 dev board (original ESP32, 4 MB flash) and a USB cable
- CC1101 module on **3.3 V**, with an antenna for the band you transmit on (a 433 MHz module for the default frequency)
- A phone with Bluetooth
- A receiver: handheld on narrow FM, or an RTL-SDR with [SDR++](https://www.sdrpp.org/) or SDR#
- [Arduino IDE 2](https://www.arduino.cc/en/software) with the **esp32** board package (Boards Manager: "esp32 by Espressif Systems")
- The **[ESP32-A2DP](https://github.com/pschatzmann/ESP32-A2DP)** library (Library Manager: search `ESP32-A2DP`, by Phil Schatzmann)

No I2S DAC or extra audio wiring. The phone stream goes straight into the radio.

## Wire the radio

| CC1101 | ESP32 |
|--------|-------|
| VCC | **3.3 V** |
| GND | GND |
| SCK | GPIO 18 |
| MISO | GPIO 19 |
| MOSI | GPIO 23 |
| CSN | GPIO 5 |
| GDO0 | GPIO 4 |

GDO0 has to be connected. The sketch holds it high so the radio stays in transmit. Pins are in `cc1101_pcm_tx/pins.h`.

Give the board a solid 3.3 V supply. Bluetooth plus a strong carrier can brown out a weak USB port.

## Upload

1. Open `cc1101_pcm_tx/cc1101_pcm_tx.ino`.
2. Board: **ESP32 Dev Module**.
3. Partition Scheme: **Huge APP (3MB No OTA/1MB SPIFFS)**. Bluetooth makes the sketch too large for the default app partition. `partitions.csv` in the sketch folder is that same layout.
4. Upload.

Open Serial Monitor at **115200**. A normal boot looks like this:

```text
mode       = NFM
frequency  = 430.600 MHz
bandwidth  = 25.0 kHz (Ham)
power      = 10/10
bt name    = CC1101-TX
```

`CC1101 init failed` means wiring or power. `Sketch too big` means the partition scheme is still the small default.

## Play from the phone

1. On the phone, open Bluetooth and connect to **CC1101-TX**.
2. Play music, a video, or a voice app.
3. Serial Monitor prints `BT: connected`. It prints `BT: disconnected` when the phone leaves.
4. Tune the receiver (see below).

The name is `BT_DEVICE_NAME` in `cc1101_pcm_tx/pcm_config.h`. The radio reconnects to the last phone automatically. With nothing playing, or no phone connected, the carrier stays up and the audio is silence.

```text
Phone (Bluetooth) → ESP32 → mono 8-bit at 44.1 kHz → CC1101
```

The ESP32 keeps about 1.5 seconds of audio buffered and waits ~100 ms after connect before sound starts, so a short gap does not click.

## Listen

Boot mode is **narrow FM** on **430.600 MHz**, Ham channel (**25 kHz** wide, **±5 kHz** deviation).

| | NFM (default) | Wide FM | AM |
|--|--|--|--|
| Serial | `mode nfm` | `mode fm` | `mode am` |
| On the air | 25 kHz, ±5 kHz | about 200 kHz | about 9 kHz |
| Receiver | NFM, 12–25 kHz filter | WFM or a ~200 kHz filter | AM |

For a tighter voice channel while in NFM:

```text
bw pmr
```

That is **12.5 kHz**, **±2.5 kHz**. `bw ham` puts the 25 kHz channel back.

`RF_CRYSTAL_CORR_HZ` in `pcm_config.h` shifts the programmed frequency to cancel crystal error (default **+14 kHz**). If the carrier shows up above 430.600 MHz, lower that number by the difference. If it shows up below, raise it.

## Change mode, frequency, and power

Type these in Serial Monitor at **115200** and send a newline. `reset` restores the defaults from `pcm_config.h` (NFM, 430.600 MHz, Ham channel, power 10).

```text
mode nfm
mode fm
mode am
freq 430600000
bw pmr
bw ham
power 5
reset
help
```

`freq` accepts the CC1101 bands: 300–348 MHz, 387–464 MHz, and 779–928 MHz.

`power` is **1** (weakest) through **10**. **10** is PATABLE `0xC0`, about +10 dBm on a typical 433 MHz module. Lower it if the phone drops, the board resets, or you need less range. The level is `RF_POWER_LEVEL_DEFAULT` in `pcm_config.h`.

Set `RF_DEBUG` to `1` in `pcm_config.h` and upload again for the extra commands `bw <Hz>`, `audio <Hz>`, `dev <Hz>`, and `cal <factor>`. With `RF_DEBUG` at `0` those are refused, and NFM bandwidth is only `pmr` or `ham`.

## If the phone skips or disconnects

The CC1101 is transmitting next to the ESP32's own Bluetooth radio.

- Drop power (`power 3` or lower) and move the CC1101 antenna away from the ESP32 module.
- Use a powered USB hub or a separate 3.3 V supply. Max power and Bluetooth together often brown out a laptop port.
- Keep the phone nearby.

A waterfall full of hash usually means the synthesizer unlocked. Check 3.3 V and the SPI wires. Changing frequency or mode pauses transmit, retunes, then starts the carrier again.

## Project layout

```text
cc1101_pcm_tx/
  cc1101_pcm_tx.ino   Bluetooth sink, serial commands, transmit task
  pcm_config.h        mode, frequency, power, Bluetooth name, presets
  bt_pcm.h            phone audio → 8-bit mono ring buffer
  cc1101.h            CC1101 setup and AM / FM / NFM
  pins.h              ESP32 pins
  partitions.csv      3 MB app partition (Huge APP)
tools/                WAV helper from the older file-playback sketch
```

This build plays the phone stream only. It does not read `data/audio.pcm`.

## Before you transmit

Transmit only on a frequency and at a power your local rules allow, and only so you can receive your own signal. A continuous carrier is restricted in many ISM bands even when the frequency itself is legal.
