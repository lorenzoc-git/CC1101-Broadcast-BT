#!/usr/bin/env python3
"""Convert 8-bit unsigned mono WAV → data/audio.pcm for LittleFS upload.

  ffmpeg -i input.wav -acodec pcm_u8 -ac 1 -ar 8000 voice.wav
  python tools/wav_to_pcm.py voice.wav -o cc1101_pcm_tx/data/audio.pcm
"""

from __future__ import annotations

import argparse
import wave
from pathlib import Path


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("wav", type=Path)
    ap.add_argument("-o", "--output", type=Path, required=True)
    args = ap.parse_args()

    with wave.open(str(args.wav), "rb") as w:
        if w.getnchannels() != 1 or w.getsampwidth() != 1:
            raise SystemExit(
                "Need 8-bit mono WAV. "
                "ffmpeg: -acodec pcm_u8 -ac 1 -ar 8000"
            )
        rate = w.getframerate()
        raw = w.readframes(w.getnframes())

    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(raw)
    print(f"Wrote {len(raw)} samples @ {rate} Hz -> {args.output}")
    print("Set PCM_SAMPLE_RATE_HZ in the sketch to match.")


if __name__ == "__main__":
    main()
