#!/usr/bin/env python3
"""Draw Lookout's footer marks and its name, and write them as masks.

Usage: make_marks.py src/lookout_marks.h [preview_dir]

Each mark is described below as strokes on a small grid, then sampled into a
16-level mask (0 paper, 15 full ink) that the kit draws in any colour. With a
preview directory, each mark is also written as a PNG, eight times its size.
"""
import math
import struct
import sys
import zlib

STROKE = 2.0      # line width in pixels
SAMPLES = 4       # samples per pixel, each way


def segment(x0, y0, x1, y1):
    def distance(x, y):
        dx, dy = x1 - x0, y1 - y0
        length = dx * dx + dy * dy
        t = 0 if not length else max(0.0, min(1.0, ((x - x0) * dx + (y - y0) * dy) / length))
        return math.hypot(x - x0 - t * dx, y - y0 - t * dy) - STROKE / 2
    return distance


def line(*points):
    return [segment(*points[i], *points[i + 1]) for i in range(len(points) - 1)]


def arc(cx, cy, radius, start, end):
    """Part of a circle, from `start` to `end` degrees, clockwise on screen from the right."""
    def distance(x, y):
        angle = math.degrees(math.atan2(y - cy, x - cx)) % 360
        if (angle - start) % 360 <= (end - start) % 360 or end - start >= 360:
            return abs(math.hypot(x - cx, y - cy) - radius) - STROKE / 2
        ends = [(cx + radius * math.cos(math.radians(a)), cy + radius * math.sin(math.radians(a))) for a in (start, end)]
        return min(math.hypot(x - ex, y - ey) for ex, ey in ends) - STROKE / 2
    return [distance]


def disc(cx, cy, radius):
    return [lambda x, y: math.hypot(x - cx, y - cy) - radius]


def box(x0, y0, x1, y1, corner):
    """A rounded rectangle outline."""
    c = corner
    return (line((x0 + c, y0), (x1 - c, y0)) + line((x0 + c, y1), (x1 - c, y1)) +
            line((x0, y0 + c), (x0, y1 - c)) + line((x1, y0 + c), (x1, y1 - c)) +
            arc(x0 + c, y0 + c, c, 180, 270) + arc(x1 - c, y0 + c, c, 270, 360) +
            arc(x1 - c, y1 - c, c, 0, 90) + arc(x0 + c, y1 - c, c, 90, 180))


def moved(shapes, dx):
    return [lambda x, y, shape=shape: shape(x - dx, y) for shape in shapes]


# Footer marks, each on a 30 x 30 grid.
HOME = (line((3, 15), (15, 4), (27, 15)) + line((6.5, 13), (6.5, 26), (23.5, 26), (23.5, 13)) +
        line((12, 26), (12, 18.5), (18, 18.5), (18, 26)))
ALERTS = (arc(15, 13.5, 8, 180, 360) + line((7, 13.5), (7, 20), (4, 23), (26, 23), (23, 20), (23, 13.5)) +
          line((15, 3), (15, 5.5)) + arc(15, 24, 3, 0, 180))
NEARBY = disc(15, 15, 2.2) + arc(15, 15, 7, 0, 360) + arc(15, 15, 12, 0, 360) + line((15, 15), (23.5, 6.5))
POI = (arc(15, 11.5, 8, 150, 390) + line((8.07, 15.5), (15, 27), (21.93, 15.5)) + arc(15, 11.5, 3, 0, 360))
REC = arc(15, 15, 11, 0, 360) + arc(15, 15, 4.5, 0, 360)      # ready: two rings
REC_ON = arc(15, 15, 11, 0, 360) + disc(15, 15, 6.5)          # recording: the centre filled


def name():
    """LOOKOUT in rounded strokes, the first two letters O with a centre, like a pair of eyes."""
    height, wide, gap = 14, 12, 4
    top, bottom = 1, height - 1
    letters, x = [], 1

    def place(shapes):
        nonlocal x
        letters.extend(moved(shapes, x))
        x += wide + gap

    round_o = box(0, top, wide, bottom, 3.5)
    place(line((0, top), (0, bottom), (wide - 1, bottom)))                                    # L
    place(round_o + disc(wide / 2, height / 2, 1.6))                                          # O
    place(round_o + disc(wide / 2, height / 2, 1.6))                                          # O
    place(line((0, top), (0, bottom)) + line((wide - 1, top), (0.5, height / 2), (wide - 1, bottom)))   # K
    place(round_o)                                                                            # O
    place(line((0, top), (0, bottom - 3.5)) + line((wide, top), (wide, bottom - 3.5)) +
          arc(3.5, bottom - 3.5, 3.5, 90, 180) + arc(wide - 3.5, bottom - 3.5, 3.5, 0, 90) +
          line((3.5, bottom), (wide - 3.5, bottom)))                                          # U
    place(line((0, top), (wide, top)) + line((wide / 2, top), (wide / 2, bottom)))            # T
    return x - gap + 1, height, letters


def mask(width, height, shapes):
    levels = []
    for py in range(height):
        for px in range(width):
            inside = 0
            for sy in range(SAMPLES):
                for sx in range(SAMPLES):
                    x, y = px + (sx + 0.5) / SAMPLES, py + (sy + 0.5) / SAMPLES
                    inside += any(shape(x, y) <= 0 for shape in shapes)
            levels.append(round(inside * 15 / SAMPLES ** 2))
    return levels


def png(path, width, height, levels, zoom=8):
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    rows = b""
    for y in range(height):
        row = b"".join(bytes([levels[y * width + x] * 17]) * zoom for x in range(width))
        rows += (b"\0" + row) * zoom
    with open(path, "wb") as out:
        out.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width * zoom, height * zoom, 8, 0, 0, 0, 0))
                  + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def main():
    if len(sys.argv) not in (2, 3):
        raise SystemExit(__doc__)
    name_width, name_height, name_shapes = name()
    marks = [("home", 30, 30, HOME), ("alerts", 30, 30, ALERTS), ("nearby", 30, 30, NEARBY),
             ("poi", 30, 30, POI), ("rec", 30, 30, REC), ("recOn", 30, 30, REC_ON), ("name", name_width, name_height, name_shapes)]
    out = ["#pragma once", '#include "skateboard/frame.h"',
           "// Written by tools/make_marks.py: Lookout's footer marks and its name, as 16-level masks.",
           "// Change the drawings there and run it again; do not edit this file by hand.",
           "namespace lookout::marks {"]
    for label, width, height, shapes in marks:
        levels = mask(width, height, shapes)
        if len(sys.argv) == 3:
            png("%s/mark_%s.png" % (sys.argv[2], label), width, height, levels)
        if len(levels) % 2:
            levels.append(0)
        packed = ["0x%02X" % (levels[i] << 4 | levels[i + 1]) for i in range(0, len(levels), 2)]
        out.append("inline constexpr uint8_t %sPixels[] = {" % label)
        out += ["    " + ",".join(packed[i:i + 24]) + "," for i in range(0, len(packed), 24)]
        out.append("};")
        out.append("inline constexpr skateboard::Mark %s{%d, %d, %sPixels};" % (label, width, height, label))
        print("%s %dx%d" % (label, width, height))
    out.append("}")
    with open(sys.argv[1], "w") as target:
        target.write("\n".join(out) + "\n")


if __name__ == "__main__":
    main()
