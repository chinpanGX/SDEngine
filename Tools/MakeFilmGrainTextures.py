# Film Grain のノイズと Bloom の Dirt のテスト画像を作る（FR-PP-02）。実行: python Tools/MakeFilmGrainTextures.py
# 種を固定した乱数から作るので、同じ内容から同じ PNG ができる。ノイズは平均 0.5 の灰色（Final.hlsl が 0.5 を引く）。
import random
import struct
import zlib
from pathlib import Path

root = Path(__file__).resolve().parent.parent
SIZE = 256


def write_png(path, size, gray_pixels):
    raw = bytearray()
    for y in range(size):
        raw.append(0)
        for x in range(size):
            v = gray_pixels[y * size + x]
            raw += bytes((v, v, v, 255))

    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)

    header = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)


def noise(seed, radius, sharpen):
    rng = random.Random(seed)
    base = [rng.random() for _ in range(SIZE * SIZE)]
    out = []
    for y in range(SIZE):
        for x in range(SIZE):
            total, count = 0.0, 0
            for dy in range(-radius, radius + 1):
                for dx in range(-radius, radius + 1):
                    total += base[((y + dy) % SIZE) * SIZE + (x + dx) % SIZE]
                    count += 1
            out.append(total / count)
    # ぼかすと振れ幅が縮むので、平均 0.5 のまま広げ直す。
    mean = sum(out) / len(out)
    spread = max(abs(v - mean) for v in out) or 1.0
    return [max(0, min(255, round((0.5 + (v - mean) / spread * 0.5 * sharpen) * 255))) for v in out]


grain = root / "Runtime" / "Resources" / "PostProcess" / "FilmGrain"
kinds = [("Thin1", 0), ("Thin2", 0), ("Medium1", 1), ("Medium2", 1), ("Medium3", 1), ("Medium4", 1),
         ("Medium5", 1), ("Medium6", 1), ("Large01", 2), ("Large02", 2)]
for index, (name, radius) in enumerate(kinds):
    write_png(grain / f"{name}.png", SIZE, noise(1000 + index, radius, 1.0))

# Dirt: 中心から外へ向かって明るい斑点が散る画像（Bloom の Dirt のテスト用）。
rng = random.Random(7)
dirt = [0] * (SIZE * SIZE)
for _ in range(60):
    cx, cy, r, v = rng.randrange(SIZE), rng.randrange(SIZE), rng.randrange(3, 14), rng.randrange(120, 255)
    for y in range(max(0, cy - r), min(SIZE, cy + r + 1)):
        for x in range(max(0, cx - r), min(SIZE, cx + r + 1)):
            d = ((x - cx) ** 2 + (y - cy) ** 2) ** 0.5 / r
            if d < 1.0:
                dirt[y * SIZE + x] = max(dirt[y * SIZE + x], round(v * (1.0 - d * d)))
write_png(root / "Samples" / "Demo" / "Assets" / "VisualTests" / "Data" / "Material" / "bloom_dirt.png", SIZE, dirt)
