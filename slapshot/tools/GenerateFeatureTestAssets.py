#!/usr/bin/env python3
"""Writes the feature test project's generated art and sound (original, made here):

    Projects/FeatureTest/Assets/Textures/*.png   sprite sheet, tileset, sprites
    Projects/FeatureTest/Assets/Audio/beep.wav   a short square-wave beep

Run from the repository's slapshot/ directory. Output is deterministic.
"""
import math
import pathlib
import struct
import sys
import zlib


def png(path, width, height, pixel):
    rows = b"".join(b"\x00" + b"".join(bytes(pixel(x, y)) for x in range(width)) for y in range(height))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    data = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
    data += chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b"")
    path.write_bytes(data)


def main():
    root = pathlib.Path("Projects/FeatureTest/Assets")
    textures = root / "Textures"
    audio = root / "Audio"
    textures.mkdir(parents=True, exist_ok=True)
    audio.mkdir(parents=True, exist_ok=True)

    # A 4-frame sprite sheet (16x16 cells): a square whose colour cycles red, green, blue, yellow.
    colors = [(230, 40, 40), (40, 200, 60), (50, 90, 230), (240, 210, 40)]

    def sheet(x, y):
        frame = x // 16
        inside = 2 <= x % 16 < 14 and 2 <= y < 14
        return (*colors[frame], 255) if inside else (0, 0, 0, 0)

    png(textures / "Sheet.png", 64, 16, sheet)

    # An 8x8 tileset of 4 tiles: brick, grass, water, a transparent-centred frame.
    def tileset(x, y):
        tile, tx, ty = x // 8, x % 8, y % 8
        if tile == 0:
            mortar = ty in (3, 7) or (tx == 7 and ty < 3) or (tx == 3 and 3 < ty < 7)
            return (90, 90, 90, 255) if mortar else (170, 60, 40, 255)
        if tile == 1:
            return (40, 160 + (tx * 7 + ty * 13) % 40, 40, 255)
        if tile == 2:
            return (30, 80, 200 + (tx + ty) % 2 * 30, 255)
        edge = tx in (0, 7) or ty in (0, 7)
        return (255, 255, 255, 255) if edge else (0, 0, 0, 0)

    png(textures / "Tiles.png", 32, 8, tileset)

    # Art for palette-indexed drawing: colours that match palette row 0 of Palette.sspal.
    shades = [(0, 0, 0, 0), (255, 255, 255, 255), (255, 0, 0, 255), (0, 0, 255, 255)]

    def indexed(x, y):
        ring = max(abs(x - 7.5), abs(y - 7.5))
        return shades[0 if ring > 7 else (1 if ring > 5 else (2 if ring > 2.5 else 3))]

    png(textures / "Indexed.png", 16, 16, indexed)

    # A ball.
    png(textures / "Ball.png", 16, 16, lambda x, y: (255, 255, 255, 255) if (x - 7.5) ** 2 + (y - 7.5) ** 2 < 56 else (0, 0, 0, 0))

    # 0.2 s of a 660 Hz square wave at 22050 Hz, mono, 16-bit.
    rate, samples = 22050, 4410
    frames = b"".join(struct.pack("<h", 6000 if math.sin(2 * math.pi * 660 * i / rate) >= 0 else -6000) for i in range(samples))
    header = b"RIFF" + struct.pack("<I", 36 + len(frames)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16)
    (audio / "Beep.wav").write_bytes(header + b"data" + struct.pack("<I", len(frames)) + frames)
    return 0


if __name__ == "__main__":
    sys.exit(main())
