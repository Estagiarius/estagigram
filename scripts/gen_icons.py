#!/usr/bin/env python3
"""Gera os icones PNG e splash do Estagigram sem dependencias externas."""

import math
import pathlib
import struct
import zlib

ROOT = pathlib.Path(__file__).resolve().parent.parent


def write_png(path: pathlib.Path, width: int, height: int, rgba: bytearray) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    raw = bytearray()
    stride = width * 4
    for y in range(height):
        raw.append(0)
        raw.extend(rgba[y * stride : (y + 1) * stride])

    def chunk(tag: bytes, payload: bytes) -> bytes:
        crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
        return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", crc)

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    idat = zlib.compress(bytes(raw), level=9)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", idat) + chunk(b"IEND", b"")
    path.write_bytes(png)


def blend_pixel(buf: bytearray, w: int, h: int, x: int, y: int, r: int, g: int, b: int, a: int) -> None:
    if x < 0 or y < 0 or x >= w or y >= h or a <= 0:
        return
    idx = (y * w + x) * 4
    if a == 255 or buf[idx + 3] == 0:
        buf[idx] = r
        buf[idx + 1] = g
        buf[idx + 2] = b
        buf[idx + 3] = a
        return
    sa = a / 255.0
    da = buf[idx + 3] / 255.0
    out_a = sa + da * (1.0 - sa)
    if out_a <= 0:
        return
    buf[idx] = int((r * sa + buf[idx] * da * (1.0 - sa)) / out_a)
    buf[idx + 1] = int((g * sa + buf[idx + 1] * da * (1.0 - sa)) / out_a)
    buf[idx + 2] = int((b * sa + buf[idx + 2] * da * (1.0 - sa)) / out_a)
    buf[idx + 3] = int(out_a * 255.0)


def point_in_triangle(px: float, py: float, ax: float, ay: float, bx: float, by: float, cx: float, cy: float) -> bool:
    v0x, v0y = cx - ax, cy - ay
    v1x, v1y = bx - ax, by - ay
    v2x, v2y = px - ax, py - ay
    dot00 = v0x * v0x + v0y * v0y
    dot01 = v0x * v1x + v0y * v1y
    dot02 = v0x * v2x + v0y * v2y
    dot11 = v1x * v1x + v1y * v1y
    dot12 = v1x * v2x + v1y * v2y
    denom = dot00 * dot11 - dot01 * dot01
    if abs(denom) < 1e-9:
        return False
    inv = 1.0 / denom
    u = (dot11 * dot02 - dot01 * dot12) * inv
    v = (dot00 * dot12 - dot01 * dot02) * inv
    return u >= 0.0 and v >= 0.0 and (u + v) <= 1.0


def render_app_icon(size: int) -> bytearray:
    buf = bytearray(size * size * 4)
    cx = (size - 1) / 2.0
    cy = (size - 1) / 2.0
    rad = size * 0.44
    for y in range(size):
        for x in range(size):
            dx = x - cx
            dy = y - cy
            d = math.hypot(dx, dy)
            if d <= rad + 0.8:
                alpha = 255 if d <= rad - 0.5 else int(max(0.0, min(1.0, (rad + 0.8 - d) / 1.3)) * 255)
                t = y / float(max(1, size - 1))
                r = int(42 * (1.0 - t) + 28 * t)
                g = int(171 * (1.0 - t) + 135 * t)
                b = int(238 * (1.0 - t) + 210 * t)
                blend_pixel(buf, size, size, x, y, r, g, b, alpha)
            # Aviao estilizado branco central
            nx = (x - cx) / rad
            ny = (y - cy) / rad
            wing = point_in_triangle(nx, ny, -0.52, 0.04, 0.50, -0.42, 0.24, 0.48)
            fold = point_in_triangle(nx, ny, -0.14, 0.14, 0.50, -0.42, -0.02, 0.42)
            if fold and d <= rad:
                blend_pixel(buf, size, size, x, y, 200, 232, 250, 255)
            elif wing and d <= rad:
                blend_pixel(buf, size, size, x, y, 255, 255, 255, 255)
    return buf


def render_splash(size: int) -> bytearray:
    buf = bytearray(size * size * 4)
    for y in range(size):
        t = y / float(max(1, size - 1))
        r = int(16 * (1.0 - t) + 10 * t)
        g = int(22 * (1.0 - t) + 15 * t)
        b = int(30 * (1.0 - t) + 22 * t)
        row = bytes((r, g, b, 255)) * size
        buf[y * size * 4 : (y + 1) * size * 4] = row
    icon = render_app_icon(180)
    ox = (size - 180) // 2
    oy = (size - 180) // 2
    for y in range(180):
        for x in range(180):
            i = (y * 180 + x) * 4
            blend_pixel(buf, size, size, ox + x, oy + y, icon[i], icon[i + 1], icon[i + 2], icon[i + 3])
    return buf


def render_mono_glyph(size: int, mode: str) -> bytearray:
    buf = bytearray(size * size * 4)
    cx = (size - 1) / 2.0
    cy = (size - 1) / 2.0
    rad = size * 0.36
    for y in range(size):
        for x in range(size):
            nx = (x - cx) / rad
            ny = (y - cy) / rad
            on = False
            if mode == "plane":
                wing = point_in_triangle(nx, ny, -0.85, 0.08, 0.85, -0.70, 0.40, 0.78)
                cut = point_in_triangle(nx, ny, -0.20, 0.22, 0.85, -0.70, 0.00, 0.55)
                on = wing and not cut
            elif mode == "reply":
                arrow = point_in_triangle(nx, ny, -0.80, -0.10, -0.15, -0.65, -0.15, 0.45)
                stem = (-0.25 <= nx <= 0.75) and (-0.28 <= ny <= 0.08)
                tail = (0.45 <= nx <= 0.75) and (-0.28 <= ny <= 0.60)
                on = arrow or stem or tail
            elif mode == "dot":
                on = math.hypot(nx, ny) <= 0.58
            elif mode == "ring":
                dist = math.hypot(nx, ny)
                on = 0.42 <= dist <= 0.65
            elif mode == "check":
                d1 = abs((ny - 0.35) - (nx + 0.10) * 1.1) < 0.20 and (-0.65 <= nx <= -0.05)
                d2 = abs((ny - 0.35) + (nx + 0.10) * 1.35) < 0.20 and (-0.10 <= nx <= 0.68)
                on = d1 or d2
            if on:
                blend_pixel(buf, size, size, x, y, 255, 255, 255, 255)
    return buf


def main() -> None:
    for s in (86, 90, 96, 110):
        write_png(ROOT / f"ui/assets/images/icon-{s}.png", s, s, render_app_icon(s))
    write_png(ROOT / "ui/assets/images/splash-720x720.png", 720, 720, render_splash(720))

    # Assets publicos do BlackBerry Hub (pasta res_hub/)
    write_png(ROOT / "res_hub/hub_account.png", 81, 81, render_mono_glyph(81, "plane"))
    write_png(ROOT / "res_hub/hub_unread.png", 64, 64, render_mono_glyph(64, "dot"))
    write_png(ROOT / "res_hub/hub_read.png", 64, 64, render_mono_glyph(64, "ring"))
    write_png(ROOT / "res_hub/action_reply.png", 81, 81, render_mono_glyph(81, "reply"))
    write_png(ROOT / "res_hub/action_markread.png", 81, 81, render_mono_glyph(81, "check"))
    write_png(ROOT / "res_hub/action_markunread.png", 81, 81, render_mono_glyph(81, "dot"))
    print("Generated Estagigram PNG icons and Hub assets.")


if __name__ == "__main__":
    main()
