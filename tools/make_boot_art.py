#!/usr/bin/env python3
"""Turn one picture into the handheld's two boot images.

Usage: make_boot_art.py picture.ppm art_dir [preview_dir]

The picture is a binary PPM (P6) of a drawing on black. Everything that is
not black is found, fitted inside each screen with a margin, and written as
raw RGB565, low byte first, one file per orientation: 480x320 and 320x480.
With a preview directory, the same two images are also written as PNG so
they can be looked at without a board.
"""
import struct
import sys
import zlib

MARGIN = 16          # pixels kept clear on the tighter axis
FLOOR = 24           # r+g+b at or below this is background


def read_ppm(path):
    data = open(path, "rb").read()
    fields, at = [], 0
    while len(fields) < 4:
        while data[at:at + 1].isspace():
            at += 1
        if data[at:at + 1] == b"#":
            at = data.index(b"\n", at)
            continue
        end = at
        while not data[end:end + 1].isspace():
            end += 1
        fields.append(data[at:end])
        at = end
    if fields[0] != b"P6" or fields[3] != b"255":
        raise SystemExit("picture must be a binary PPM with 8-bit colour")
    width, height = int(fields[1]), int(fields[2])
    pixels = data[at + 1:]
    if len(pixels) != width * height * 3:
        raise SystemExit("picture is cut short")
    return width, height, pixels


def drawn_box(width, height, pixels):
    left, top, right, bottom = width, height, -1, -1
    for y in range(height):
        row = pixels[y * width * 3:(y + 1) * width * 3]
        if max(row) * 3 <= FLOOR:
            continue
        for x in range(width):
            if row[x * 3] + row[x * 3 + 1] + row[x * 3 + 2] > FLOOR * 4:
                left = min(left, x)
                right = max(right, x)
                top = min(top, y)
                bottom = max(bottom, y)
    if right < 0:
        raise SystemExit("picture is all background")
    return left, top, right + 1, bottom + 1


def fit(width, height, pixels, box, out_w, out_h):
    """The drawn part, centred in out_w x out_h, averaged down from the picture."""
    left, top, right, bottom = box
    scale = min((out_w - 2 * MARGIN) / (right - left), (out_h - 2 * MARGIN) / (bottom - top))
    # Where the output's corner sits in the picture, so the drawing lands centred.
    start_x = (left + right) / 2 - out_w / 2 / scale
    start_y = (top + bottom) / 2 - out_h / 2 / scale
    out = bytearray(out_w * out_h * 3)
    for oy in range(out_h):
        y0 = int(start_y + oy / scale)
        y1 = max(y0 + 1, int(start_y + (oy + 1) / scale))
        for ox in range(out_w):
            x0 = int(start_x + ox / scale)
            x1 = max(x0 + 1, int(start_x + (ox + 1) / scale))
            r = g = b = n = 0
            for y in range(max(y0, 0), min(y1, height)):
                at = (y * width + max(x0, 0)) * 3
                for _ in range(max(x0, 0), min(x1, width)):
                    r += pixels[at]
                    g += pixels[at + 1]
                    b += pixels[at + 2]
                    at += 3
                    n += 1
            if n and r + g + b > FLOOR * n:
                at = (oy * out_w + ox) * 3
                out[at], out[at + 1], out[at + 2] = r // n, g // n, b // n
    return bytes(out)


def rgb565(rgb):
    words = [((rgb[i] >> 3) << 11) | ((rgb[i + 1] >> 2) << 5) | (rgb[i + 2] >> 3)
             for i in range(0, len(rgb), 3)]
    return struct.pack("<%dH" % len(words), *words)


def png(path, width, height, rgb):
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    rows = b"".join(b"\0" + rgb[y * width * 3:(y + 1) * width * 3] for y in range(height))
    with open(path, "wb") as out:
        out.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                  + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def main():
    if len(sys.argv) not in (3, 4):
        raise SystemExit(__doc__)
    width, height, pixels = read_ppm(sys.argv[1])
    box = drawn_box(width, height, pixels)
    for name, out_w, out_h in (("landscape", 480, 320), ("portrait", 320, 480)):
        rgb = fit(width, height, pixels, box, out_w, out_h)
        with open("%s/boot_art_%s.rgb565" % (sys.argv[2], name), "wb") as out:
            out.write(rgb565(rgb))
        if len(sys.argv) == 4:
            png("%s/boot_art_%s.png" % (sys.argv[3], name), out_w, out_h, rgb)
        print("%s %dx%d" % (name, out_w, out_h))


if __name__ == "__main__":
    main()
