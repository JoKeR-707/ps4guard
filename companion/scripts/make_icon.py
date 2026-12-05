#!/usr/bin/env python3
"""Generate a 512x512 PS4Guard Companion PKG icon0.png without external dependencies."""
import math
import pathlib
import struct
import sys
import zlib

W, H = 512, 512


def png_chunk(tag: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def render_icon() -> bytes:
    rows = []
    cx, cy = W / 2.0, H / 2.0
    for y in range(H):
        row = bytearray([0])  # PNG filter type 0
        for x in range(W):
            dx = (x - cx) / 256.0
            dy = (y - cy) / 256.0
            dist = math.hypot(dx, dy)

            # Deep dark background with subtle radial blue glow
            glow = max(0.0, 1.0 - dist * 1.15)
            r = int(11 + 14 * glow)
            g = int(15 + 28 * glow)
            b = int(23 + 62 * glow)

            # Shield silhouette centered at (256, 256)
            sx = abs(x - 256) / 150.0
            sy = (y - 246) / 170.0
            in_shield = False
            on_border = False
            if -0.92 <= sy <= 0.98:
                if sy <= 0.15:
                    half_w = 0.92 - max(0.0, (-0.75 - sy) * 0.5)
                else:
                    t = (sy - 0.15) / 0.83
                    half_w = 0.92 * (1.0 - t * t)
                if sx <= half_w:
                    in_shield = True
                    if sx >= half_w - 0.08 or sy <= -0.84:
                        on_border = True

            if in_shield:
                if on_border:
                    r, g, b = 59, 130, 246  # Accent blue border
                else:
                    r, g, b = 22, 36, 58    # Shield interior

                # Inner lock shackle + body in crisp light blue / white
                lx = x - 256
                ly = y - 262
                # Lock body
                if -44 <= lx <= 44 and -4 <= ly <= 62:
                    r, g, b = 238, 242, 248
                    if -8 <= lx <= 8 and 18 <= ly <= 42:
                        r, g, b = 59, 130, 246
                # Lock shackle arch
                elif ly < -4:
                    rd = math.hypot(lx, ly + 8)
                    if 22 <= rd <= 36 and ly >= -54:
                        r, g, b = 96, 165, 250

            row.extend((r, g, b))
        rows.append(bytes(row))

    raw = b"".join(rows)
    ihdr = struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0)
    return (
        b"\x89PNG\r\n\x1a\n"
        + png_chunk(b"IHDR", ihdr)
        + png_chunk(b"IDAT", zlib.compress(raw, level=9))
        + png_chunk(b"IEND", b"")
    )


if __name__ == "__main__":
    out_path = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "sce_sys/icon0.png")
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(render_icon())
    print(f"Generated {out_path} ({out_path.stat().st_size} bytes)")
