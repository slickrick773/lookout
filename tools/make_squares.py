#!/usr/bin/env python3
"""Turn web-map squares in PNG into the plain squares the manager reads from its card.

    make_squares.py IN OUT --credit "WHOSE MAP IT IS"

IN holds squares as <zoom>/<column>/<row>.png, each 256 by 256, the way map tools write them.
OUT gets <zoom>/<column>/<row>.565 for each, 131,072 bytes of RGB565 with the low byte first and no
header, and credit.txt with the line the page shows. Copy OUT to the card as its maps folder.

Nothing is fetched: where the PNG squares come from, and whether they may be kept, is for whoever
runs this to settle first. The credit is asked for because most maps require one to be shown.

PNG as most tools write it is read: eight bits a channel, grey, colour or a palette, with or
without transparency (drawn over white), not interlaced. Only the standard library is used.
"""
import os
import struct
import sys
import zlib

SIDE = 256
DEEPEST = 18


def read_png(data):
    """(width, height, rows of RGB bytes). Raises ValueError for what is not read."""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    at, header, palette, clear, packed = 8, None, None, None, b""
    while at + 8 <= len(data):
        length, kind = struct.unpack(">I4s", data[at:at + 8])
        body = data[at + 8:at + 8 + length]
        at += 12 + length
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"PLTE":
            palette = body
        elif kind == b"tRNS":
            clear = body
        elif kind == b"IDAT":
            packed += body
        elif kind == b"IEND":
            break
    if not header:
        raise ValueError("no header")
    width, height, depth, colour, _, _, interlace = header
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}.get(colour)
    if depth != 8 or channels is None or interlace:
        raise ValueError("only eight bits a channel, not interlaced, is read")
    if colour == 3 and not palette:
        raise ValueError("a palette picture with no palette")
    raw = zlib.decompress(packed)
    stride = width * channels
    if len(raw) != (stride + 1) * height:
        raise ValueError("the picture's data is not its size")
    rows, before = [], bytearray(stride)
    for y in range(height):
        kind = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            left = line[i - channels] if i >= channels else 0
            up = before[i]
            corner = before[i - channels] if i >= channels else 0
            if kind == 1:
                line[i] = (line[i] + left) & 255
            elif kind == 2:
                line[i] = (line[i] + up) & 255
            elif kind == 3:
                line[i] = (line[i] + (left + up) // 2) & 255
            elif kind == 4:
                p = left + up - corner
                a, b, c = abs(p - left), abs(p - up), abs(p - corner)
                line[i] = (line[i] + (left if a <= b and a <= c else up if b <= c else corner)) & 255
            elif kind != 0:
                raise ValueError("an unknown line filter")
        before = line
        rgb = bytearray(width * 3)
        for x in range(width):
            if colour == 0:
                r = g = b = line[x]
                alpha = 255
            elif colour == 2:
                r, g, b = line[x * 3:x * 3 + 3]
                alpha = 255
            elif colour == 3:
                index = line[x]
                r, g, b = palette[index * 3:index * 3 + 3]
                alpha = clear[index] if clear and index < len(clear) else 255
            elif colour == 4:
                r = g = b = line[x * 2]
                alpha = line[x * 2 + 1]
            else:
                r, g, b, alpha = line[x * 4:x * 4 + 4]
            if alpha != 255:                            # Over white, as a map with no ground would show.
                r, g, b = [(v * alpha + 255 * (255 - alpha)) // 255 for v in (r, g, b)]
            rgb[x * 3:x * 3 + 3] = bytes((r, g, b))
        rows.append(bytes(rgb))
    return width, height, rows


def rgb565(rows):
    out = bytearray()
    for row in rows:
        for x in range(0, len(row), 3):
            out += struct.pack("<H", (row[x] & 0xF8) << 8 | (row[x + 1] & 0xFC) << 3 | row[x + 2] >> 3)
    return bytes(out)


def squares(root):
    """Every <zoom>/<column>/<row>.png under root, as (zoom, column, row, path), in order."""
    found = []
    for zoom in sorted(os.listdir(root)):
        if not zoom.isdigit() or int(zoom) > DEEPEST or not os.path.isdir(os.path.join(root, zoom)):
            continue
        for column in sorted(os.listdir(os.path.join(root, zoom))):
            folder = os.path.join(root, zoom, column)
            if not column.isdigit() or not os.path.isdir(folder):
                continue
            for name in sorted(os.listdir(folder)):
                row, end = os.path.splitext(name)
                if end.lower() == ".png" and row.isdigit():
                    found.append((int(zoom), int(column), int(row), os.path.join(folder, name)))
    return found


def convert(source, target, credit):
    """Returns (made, refused): squares written, and (path, why) for each that was not."""
    made, refused = 0, []
    for zoom, column, row, path in squares(source):
        across = 1 << zoom
        if column >= across or row >= across:
            refused.append((path, "no such square at that zoom"))
            continue
        try:
            with open(path, "rb") as f:
                width, height, rows = read_png(f.read())
        except (ValueError, zlib.error, struct.error, IndexError) as error:
            refused.append((path, str(error)))
            continue
        if (width, height) != (SIDE, SIDE):
            refused.append((path, "%d by %d, not 256 by 256" % (width, height)))
            continue
        folder = os.path.join(target, str(zoom), str(column))
        os.makedirs(folder, exist_ok=True)
        with open(os.path.join(folder, "%d.565" % row), "wb") as f:
            f.write(rgb565(rows))
        made += 1
    os.makedirs(target, exist_ok=True)
    with open(os.path.join(target, "credit.txt"), "w") as f:
        f.write(credit.strip()[:39] + "\n")
    return made, refused


def main(argv):
    if len(argv) != 4 or argv[2] != "--credit" or not argv[3].strip() or not os.path.isdir(argv[0]):
        sys.exit(__doc__)
    made, refused = convert(argv[0], argv[1], argv[3])
    for path, why in refused:
        print("left out: %s (%s)" % (path, why))
    print("%d squares, %.1f MB, %d left out" % (made, made * SIDE * SIDE * 2 / 1e6, len(refused)))
    return 1 if refused else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
