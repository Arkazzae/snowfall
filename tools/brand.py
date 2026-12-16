#!/usr/bin/env python3
"""Draw the repository artwork from the firmware's own screen.

The landscape comes from app/snowfall/landscape.h and the letters from the
5x7 font in display.c, so the pictures match the FM-1 display pixel for pixel.
Standard library only. Writes PNG and SVG files to assets/.
"""

import re
import struct
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / "app" / "snowfall"
OUT = ROOT / "assets"


def rgb(r, g, b):
    """Round through RGB565, like the RGB() macro on the device."""
    v = (r >> 3) << 11 | (g >> 2) << 5 | (b >> 3)
    return expand(v)


def expand(v):
    return (round((v >> 11) * 255 / 31), round(((v >> 5) & 63) * 255 / 63), round((v & 31) * 255 / 31))


INK = rgb(7, 15, 31)
ICE = rgb(132, 244, 238)
FOG = rgb(140, 173, 201)
WHITE = (255, 255, 255)


def table(source, name):
    body = re.search(name + r"\[\d*\]\s*=\s*\{(.*?)\};", source, re.S)[1]
    return [int(x) for x in re.findall(r"-?\d+", body)]


def landscape():
    """Decode the run-length rows into a 240 x 148 grid of RGB tuples."""
    source = (APP / "landscape.h").read_text()
    palette, runs, offsets = (table(source, n) for n in ("palette", "runs", "offsets"))
    rows = []
    for start in offsets:
        row, at = [], start
        while len(row) < 240:
            count, index = runs[at], runs[at + 1]
            if index == 255:
                color = expand(runs[at + 2] << 8 | runs[at + 3])
                at += 4
            else:
                color = expand(palette[index])
                at += 2
            row += [color] * count
        rows.append(row)
    return rows


def font():
    source = (APP / "display.c").read_text()
    body = re.search(r"font\[36\]\[5\]\s*=\s*\{(.*)\}\};", source, re.S)[1]
    values = [int(x, 16) if x.startswith("0x") else int(x) for x in re.findall(r"0x[0-9a-f]+|\d+", body)]
    glyphs = [values[i : i + 5] for i in range(0, len(values), 5)]
    assert len(glyphs) == 36
    return glyphs


class Canvas:
    def __init__(self, w, h, fill):
        self.w, self.h = w, h
        self.px = [[fill] * w for _ in range(h)]

    def set(self, x, y, c):
        if 0 <= x < self.w and 0 <= y < self.h:
            self.px[y][x] = c

    def rect(self, x, y, w, h, c):
        for j in range(y, y + h):
            for i in range(x, x + w):
                self.set(i, j, c)

    def paste(self, rows, x0, y0):
        for j, row in enumerate(rows):
            for i, c in enumerate(row):
                self.set(x0 + i, y0 + j, c)

    def line(self, x, y, ex, ey, c, unit=1, at=(0, 0)):
        """Bresenham, as line() in display.c, in screen pixels of size unit."""
        dx, dy = abs(ex - x), -abs(ey - y)
        err = dx + dy
        while True:
            self.rect(at[0] + x * unit, at[1] + y * unit, unit, unit, c)
            if x == ex and y == ey:
                break
            e = 2 * err
            if e >= dy:
                err += dy
                x += 1 if x < ex else -1
            if e <= dx:
                err += dx
                y += 1 if y < ey else -1

    def text(self, x, y, s, c, unit=1):
        """text() in display.c: 2 x 2 dots, one pixel apart, 8 pixel advance.
        x and y are output pixels, unit is the size of one screen pixel."""
        glyphs = font()
        for ch in s.upper():
            if ch.isdigit():
                cols = glyphs[ord(ch) - 48]
            elif ch.isalpha():
                cols = glyphs[ord(ch) - 55]
            elif ch == "-":
                cols = [8] * 5
            else:
                cols = [0] * 5
            for i, col in enumerate(cols):
                for j in range(7):
                    if col >> j & 1:
                        self.rect(x + i * unit, y + (1 + 2 * j) * unit, 2 * unit, 2 * unit, c)
            x += 8 * unit
        return x

    def flake(self, x, y, c, unit=1):
        """flake() in display.c, centred on output pixel x, y."""
        at = (x, y)
        self.line(0, -7, 0, 7, c, unit, at)
        self.line(-6, -4, 6, 4, c, unit, at)
        self.line(-6, 4, 6, -4, c, unit, at)
        for s in (-1, 1):
            self.line(-2, 6 * s, 0, s * 4, c, unit, at)
            self.line(2, 6 * s, 0, s * 4, c, unit, at)
            self.line(6 * s, -1, 6 * s, 1, c, unit, at)

    def scaled(self, k):
        out = Canvas(self.w * k, self.h * k, INK)
        out.px = [[c for c in row for _ in range(k)] for row in self.px for _ in range(k)]
        return out

    def png(self, path):
        raw = b"".join(b"\0" + bytes(v for c in row for v in c) for row in self.px)

        def chunk(kind, data):
            return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

        header = struct.pack(">IIBBBBB", self.w, self.h, 8, 2, 0, 0, 0)
        data = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(raw, 9))
        path.write_bytes(data + chunk(b"IEND", b""))
        print(path.relative_to(ROOT), f"{self.w}x{self.h}", len(data) // 1024, "KiB")


def widened(land, margin):
    """Let the outer forest run a little further than the 240-pixel screen."""
    return [[row[0]] * margin + row + [row[-1]] * margin for row in land]


def wordmark(canvas, x, y, unit):
    """Flake and name, as in the top bar of the display. x, y: top left."""
    shadow = rgb(4, 9, 20)
    for d, flake, name in ((unit // 2, shadow, shadow), (0, ICE, WHITE)):
        canvas.flake(x + d + 6 * unit, y + d + 8 * unit, flake, unit)
        canvas.text(x + d + 16 * unit, y + d, "Snowfall", name, unit)


def caption(canvas, x, y, s, unit):
    canvas.text(x + unit // 2, y + unit // 2, s, rgb(4, 9, 20), unit)
    canvas.text(x, y, s, rgb(214, 236, 246), unit)


def scene(land, top, rows):
    art = Canvas(256, rows, INK)
    art.paste(widened(land, 8)[top : top + rows], 0, 0)
    return art.scaled(5)


def social(land):
    """1280 x 640 link preview: most of the scene at five times its size."""
    big = scene(land, 0, 128)
    wordmark(big, 48, 40, 8)
    text = "Ambient synth for the FM-1"
    caption(big, (1280 - len(text) * 8 * 3) // 2, 640 - 15 * 3 - 28, text, 3)
    big.png(OUT / "social-preview.png")


def banner(land):
    """1280 x 320 README header: sky, moon and the tops of the ridges."""
    big = scene(land, 0, 64)
    wordmark(big, 48, 36, 8)
    big.png(OUT / "banner.png")


def mark():
    """512 x 512 square icon: the display flake on night ink."""
    icon = Canvas(512, 512, INK)
    icon.flake(256 - 12, 256 - 12, ICE, 24)
    icon.png(OUT / "icon.png")
    # The same flake as an SVG, one square per lit pixel.
    lit = Canvas(19, 19, None)
    lit.flake(9, 9, ICE)
    cells = "".join(
        f'<rect x="{x}" y="{y}" width="1" height="1"/>'
        for y, row in enumerate(lit.px)
        for x, c in enumerate(row)
        if c
    )
    svg = (
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 19 19" shape-rendering="crispEdges">'
        f'<title>Snowfall</title><rect width="19" height="19" rx="3" fill="#{"%02x%02x%02x" % INK}"/>'
        f'<g fill="#{"%02x%02x%02x" % ICE}">{cells}</g></svg>\n'
    )
    (OUT / "icon.svg").write_text(svg)
    print("assets/icon.svg")


def main():
    OUT.mkdir(exist_ok=True)
    land = landscape()
    social(land)
    banner(land)
    mark()


if __name__ == "__main__":
    main()
