#!/usr/bin/env python3
"""Draws the Stellar app icon: a solid planet wrapped by one tilted orbit, off-white on a dark tile.

Usage, from the repository root:  python3 packaging/make_icon.py
Writes assets/stellar-ide.png (128 px), assets/icons/NxN/apps/stellar-ide.png and src/ui/app_icon.hpp.
Needs numpy and Pillow.
"""
import pathlib
import numpy as np
from PIL import Image

ROOT = pathlib.Path(__file__).resolve().parent.parent


def render(size, ss=4):
    n = size * ss
    ax = (np.arange(n) + 0.5) / n * 2 - 1
    x, y = np.meshgrid(ax, ax)
    # The stroke thickens at small sizes so the orbit survives at 16 px.
    w = 0.034 if size >= 128 else 0.05 if size >= 48 else 0.075
    aa = 3.0 / n
    line = lambda d, width=w: np.clip((width / 2 - np.abs(d)) / aa + 0.5, 0, 1)
    fill = lambda d: np.clip(-d / aa + 0.5, 0, 1)
    r = np.hypot(x, y)
    planet = r - 0.36
    # The orbit: an ellipse that rises to the right.
    t = np.radians(21)
    u = x * np.cos(t) - y * np.sin(t)
    v = x * np.sin(t) + y * np.cos(t)
    a, b = 0.76, 0.235
    k = np.hypot(u / a, v / b) + 1e-9
    orbit = (k - 1) / (np.hypot(u / (a * a), v / (b * b)) / k + 1e-9)
    # Its lower half is nearer than the planet: there it cuts a dark margin through the body.
    front = (v > 0).astype(float)
    body = fill(planet) * (1 - line(orbit, w * 2.6) * front)
    ring = line(orbit) * np.clip(front + (1 - fill(planet - w)), 0, 1)
    mark = np.clip(body + ring, 0, 1)[..., None]
    dark = np.array([20, 18, 18.0]) + np.exp(-(r / 0.9) ** 2)[..., None] * np.array([8, 7, 7.0])
    rgb = dark * (1 - mark) + np.array([236, 234, 230.0]) * mark
    corner = 0.225
    q = np.maximum(np.abs(x) - (0.94 - corner), 0), np.maximum(np.abs(y) - (0.94 - corner), 0)
    alpha = np.clip(-(np.hypot(*q) - corner) * n / 2 + 0.5, 0, 1)
    out = np.dstack([np.clip(rgb, 0, 255), alpha * 255]).astype(np.uint8)
    return Image.fromarray(out, "RGBA").resize((size, size), Image.LANCZOS)


def main():
    render(128, 6).save(ROOT / "assets" / "stellar-ide.png")
    for size in (16, 24, 32, 48, 64, 256, 512):
        render(size, 2 if size >= 256 else 6).save(ROOT / "assets" / "icons" / f"{size}x{size}" / "apps" / "stellar-ide.png")
    data = render(64, 6).tobytes()
    rows = [", ".join(f"0x{byte:02x}" for byte in data[i:i + 16]) for i in range(0, len(data), 16)]
    (ROOT / "src" / "ui" / "app_icon.hpp").write_text(
        "#pragma once\n\n#include <cstdint>\n\n"
        "// The 64px window icon, written by packaging/make_icon.py. Do not edit by hand.\n"
        "namespace stellar::app_icon {\ninline constexpr int width = 64;\ninline constexpr int height = 64;\n"
        "inline constexpr uint8_t rgba[] = {\n    " + ",\n    ".join(rows) + "\n};\n} // namespace stellar::app_icon\n")


if __name__ == "__main__":
    main()
