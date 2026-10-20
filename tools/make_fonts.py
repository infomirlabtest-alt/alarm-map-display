#!/usr/bin/env python3
"""
Генератор сглаженных шрифтов VLW (формат Processing / TFT_eSPI / LovyanGFX)
с кириллицей (включая і, ї, є, ґ) для прошивки.

  python tools/make_fonts.py
  python tools/make_fonts.py --regular path/Roboto-Regular.ttf --bold path/Roboto-Bold.ttf

По умолчанию ищет Segoe UI (Windows) или DejaVu Sans (Linux).
Рекомендуется любой свободный шрифт с хорошей кириллицей: Roboto, Inter, PT Sans, Montserrat.
"""
import argparse
import struct
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

OUT = Path(__file__).resolve().parent.parent / "firmware" / "data" / "fonts"

CANDIDATES = {
    "regular": ["C:/Windows/Fonts/segoeui.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                "/System/Library/Fonts/Supplemental/Arial.ttf"],
    "bold": ["C:/Windows/Fonts/segoeuib.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
             "/System/Library/Fonts/Supplemental/Arial Bold.ttf"],
}

TEXT_CHARS = (
    [chr(c) for c in range(0x20, 0x7F)]
    + [chr(c) for c in range(0x410, 0x450)]          # А..я
    + list("ЄІЇєіїҐґЁё°«»—–…№’ʼ·•−")
)
DIGIT_CHARS = list("0123456789:+-−.,°C% ")
CLOCK_CHARS = list("0123456789: ")

# имя файла, стиль, размер (px), набор символов
FONTS = [
    ("f16.vlw", "regular", 16, TEXT_CHARS),
    ("f20.vlw", "regular", 20, TEXT_CHARS),
    ("f28b.vlw", "bold", 28, TEXT_CHARS),
    ("f44b.vlw", "bold", 44, TEXT_CHARS),
    ("d96b.vlw", "bold", 96, DIGIT_CHARS),
    ("d150b.vlw", "bold", 150, CLOCK_CHARS),
]


def find(style, override):
    if override:
        return override
    for p in CANDIDATES[style]:
        if Path(p).exists():
            return p
    sys.exit(f"Не найден TTF для стиля '{style}'. Укажите --{style} путь/к/шрифту.ttf")


def make_vlw(ttf: str, size: int, chars, out: Path):
    font = ImageFont.truetype(ttf, size)
    ascent, descent = font.getmetrics()
    glyphs = []
    for ch in sorted(set(chars), key=ord):
        if font.getmask(ch).getbbox() is None and ch != " ":
            # символа нет в шрифте — пропускаем, чтобы не рисовать «квадратики»
            if ch.strip():
                continue
        l, t, r, b = font.getbbox(ch, anchor="ls")
        w, h = max(r - l, 1), max(b - t, 1)
        img = Image.new("L", (w, h), 0)
        if ch.strip():
            ImageDraw.Draw(img).text((-l, -t), ch, font=font, fill=255, anchor="ls")
        adv = int(round(font.getlength(ch)))
        glyphs.append((ord(ch), h, w, adv, -t, l, img.tobytes()))

    data = bytearray()
    data += struct.pack(">6i", len(glyphs), 11, size, 0, ascent, descent)
    for u, h, w, adv, dy, dx, _ in glyphs:
        data += struct.pack(">7i", u, h, w, adv, dy, dx, 0)
    for *_, bmp in glyphs:
        data += bmp
    out.write_bytes(bytes(data))
    print(f"  {out.name:10s} {size:3d}px  {len(glyphs):3d} гліфів  {len(data) / 1024:6.1f} KB")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--regular")
    ap.add_argument("--bold")
    a = ap.parse_args()
    paths = {"regular": find("regular", a.regular), "bold": find("bold", a.bold)}
    print(f"Шрифты: {paths}")
    OUT.mkdir(parents=True, exist_ok=True)
    for name, style, size, chars in FONTS:
        make_vlw(paths[style], size, chars, OUT / name)


if __name__ == "__main__":
    main()
