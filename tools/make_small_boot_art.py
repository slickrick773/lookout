#!/usr/bin/env python3
"""Make a small screen's boot image from the handheld's landscape one.

Usage: make_small_boot_art.py boot_art_landscape.rgb565 width height out.rgb565 [preview.png]

The handheld's 480x320 image (raw RGB565, low byte first) is read back, the
drawing in it found and fitted inside width x height with a small margin, and
written as raw RGB565, HIGH byte first: the order a small SPI panel takes its
pixels in, so a node can send the file as it stands.
"""
import struct
import sys

import make_boot_art as art


def main():
    if len(sys.argv) not in (5, 6):
        raise SystemExit(__doc__)
    data = open(sys.argv[1], "rb").read()
    if len(data) != 480 * 320 * 2:
        raise SystemExit("not the handheld's 480x320 image")
    words = struct.unpack("<%dH" % (len(data) // 2), data)
    rgb = bytearray()
    for w in words:
        r, g, b = w >> 11, (w >> 5) & 63, w & 31
        rgb += bytes(((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)))
    width, height = int(sys.argv[2]), int(sys.argv[3])
    art.MARGIN = 3
    small = art.fit(480, 320, bytes(rgb), art.drawn_box(480, 320, bytes(rgb)), width, height)
    out = [((small[i] >> 3) << 11) | ((small[i + 1] >> 2) << 5) | (small[i + 2] >> 3) for i in range(0, len(small), 3)]
    with open(sys.argv[4], "wb") as f:
        f.write(struct.pack(">%dH" % len(out), *out))
    if len(sys.argv) == 6:
        art.png(sys.argv[5], width, height, small)
    print("%dx%d" % (width, height))


if __name__ == "__main__":
    main()
