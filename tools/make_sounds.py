#!/usr/bin/env python3
"""
Голосовые оповещения для динамика (MAX98357A): сирена/сигнал + фраза.

  python tools/make_sounds.py
  python tools/make_sounds.py --voice uk-UA-OstapNeural     # мужской голос
  python tools/make_sounds.py --no-tts                      # только сирены, без интернета

Фразы озвучиваются через Microsoft Edge TTS (нужен интернет; на сервис уходит
только текст фраз). Результат — WAV 22050 Гц, 16 бит, моно в firmware/data/sounds/.
Свои записи можно положить туда же под теми же именами.
"""
import argparse
import asyncio
import struct
from pathlib import Path

import numpy as np

OUT = Path(__file__).resolve().parent.parent / "firmware" / "data" / "sounds"
RATE = 22050

PHRASES = {
    "urgent": "Увага! Повітряна тривога! Негайно прямуйте до укриття.",
    "alert": "Увага! Тривога в області, поруч із вами.",
    "clear": "Відбій повітряної тривоги.",
}


def sweep(f0, f1, ms, amp=0.8, decay=False):
    n = int(RATE * ms / 1000)
    f = np.linspace(f0, f1, n)
    ph = np.cumsum(2 * np.pi * f / RATE)
    s = np.sin(ph) + 0.25 * np.sin(3 * ph)
    env = np.full(n, amp)
    fade = RATE // 200
    env[:fade] *= np.linspace(0, 1, fade)
    env[-fade:] *= np.linspace(1, 0, fade)
    if decay:
        env *= np.exp(-3 * np.linspace(0, 1, n))
    return s * env * 0.8


def silence(ms):
    return np.zeros(int(RATE * ms / 1000))


# Те же сигналы, что синтезирует прошивка (audio.cpp)
def prefix(name):
    if name == "urgent":
        return np.concatenate([np.concatenate([sweep(650, 1350, 250, .9), sweep(1350, 650, 250, .9)])
                               for _ in range(6)])
    if name == "alert":
        return np.concatenate([sweep(500, 1100, 1200), sweep(1100, 500, 1200)])
    return np.concatenate([sweep(988, 988, 350, .7, True), silence(60), sweep(784, 784, 600, .7, True)])


async def tts(text, voice):
    import edge_tts
    mp3 = bytearray()
    async for chunk in edge_tts.Communicate(text, voice, rate="-5%").stream():
        if chunk["type"] == "audio":
            mp3 += chunk["data"]
    return bytes(mp3)


def decode(mp3: bytes) -> np.ndarray:
    import miniaudio
    d = miniaudio.decode(mp3, output_format=miniaudio.SampleFormat.SIGNED16, nchannels=1, sample_rate=RATE)
    s = np.frombuffer(d.samples, dtype=np.int16).astype(np.float32) / 32768
    peak = np.max(np.abs(s)) or 1
    return s / peak * 0.9  # нормализация громкости голоса


def write_wav(path: Path, s: np.ndarray):
    pcm = (np.clip(s, -1, 1) * 32767).astype("<i2").tobytes()
    hdr = b"RIFF" + struct.pack("<I", 36 + len(pcm)) + b"WAVE"
    hdr += b"fmt " + struct.pack("<IHHIIHH", 16, 1, 1, RATE, RATE * 2, 2, 16)
    hdr += b"data" + struct.pack("<I", len(pcm))
    path.write_bytes(hdr + pcm)
    print(f"  {path.name:11s} {len(s) / RATE:4.1f} с  {len(pcm) / 1024:5.0f} KB")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--voice", default="uk-UA-PolinaNeural")
    ap.add_argument("--no-tts", action="store_true")
    a = ap.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    for name, text in PHRASES.items():
        parts = [prefix(name), silence(300)]
        if not a.no_tts:
            parts += [decode(asyncio.run(tts(text, a.voice))), silence(200)]
        write_wav(OUT / f"{name}.wav", np.concatenate(parts))


if __name__ == "__main__":
    main()
