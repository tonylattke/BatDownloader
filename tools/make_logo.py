"""Genera assets/logo.png y assets/logo.ico (sin dependencias externas).

Logo: cuadrado redondeado oscuro con una flecha de descarga amarilla y
dos alas de murciélago estilizadas.  Uso:  python tools/make_logo.py
"""
import math
import os
import struct
import zlib

BG = (0x1A, 0x1C, 0x22, 255)
ACCENT = (0xF5, 0xC5, 0x42, 255)
WING = (0x34, 0x4A, 0x6E, 255)


def inside_rounded_rect(x, y, size, radius):
    cx = min(max(x, radius), size - radius)
    cy = min(max(y, radius), size - radius)
    return (x - cx) ** 2 + (y - cy) ** 2 <= radius ** 2


def point_in_polygon(px, py, poly):
    inside = False
    j = len(poly) - 1
    for i in range(len(poly)):
        xi, yi = poly[i]
        xj, yj = poly[j]
        if (yi > py) != (yj > py) and px < (xj - xi) * (py - yi) / (yj - yi) + xi:
            inside = not inside
        j = i
    return inside


def render(size):
    s = size / 256.0
    arrow = [(108, 40), (148, 40), (148, 120), (184, 120), (128, 182), (72, 120), (108, 120)]
    bar = [(64, 198), (192, 198), (192, 218), (64, 218)]
    # Alas: dos triángulos festoneados a los lados de la flecha
    left_wing = [(26, 92), (92, 112), (100, 150), (74, 138), (58, 156), (46, 132), (24, 140)]
    right_wing = [(256 - x, y) for x, y in left_wing]
    shapes = [(left_wing, WING), (right_wing, WING), (arrow, ACCENT), (bar, ACCENT)]
    rows = []
    samples = 3  # suavizado por supermuestreo
    for y in range(size):
        row = bytearray([0])
        for x in range(size):
            acc = [0, 0, 0, 0]
            for sy in range(samples):
                for sx in range(samples):
                    fx = (x + (sx + 0.5) / samples) / s
                    fy = (y + (sy + 0.5) / samples) / s
                    color = (0, 0, 0, 0)
                    if inside_rounded_rect(fx, fy, 256, 48):
                        color = BG
                        for poly, c in shapes:
                            if point_in_polygon(fx, fy, poly):
                                color = c
                    for k in range(4):
                        acc[k] += color[k]
            n = samples * samples
            row.extend(int(round(v / n)) for v in acc)
        rows.append(bytes(row))
    raw = b"".join(rows)

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    ihdr = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")


def write_ico(path, pngs):
    header = struct.pack("<HHH", 0, 1, len(pngs))
    offset = 6 + 16 * len(pngs)
    entries = b""
    data = b""
    for size, png in pngs:
        dim = 0 if size >= 256 else size
        entries += struct.pack("<BBBBHHII", dim, dim, 0, 0, 1, 32, len(png), offset + len(data))
        data += png
    with open(path, "wb") as f:
        f.write(header + entries + data)


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    assets = os.path.join(root, "assets")
    os.makedirs(assets, exist_ok=True)
    big = render(256)
    with open(os.path.join(assets, "logo.png"), "wb") as f:
        f.write(big)
    write_ico(os.path.join(assets, "logo.ico"), [(16, render(16)), (32, render(32)), (48, render(48)), (256, big)])
    print("assets/logo.png y assets/logo.ico generados")


if __name__ == "__main__":
    main()
