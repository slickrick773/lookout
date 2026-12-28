"""tools/make_squares.py: PNG squares in, the manager's plain squares out. Made-up pictures only."""
import os
import struct
import sys
import tempfile
import zlib

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))
import make_squares as tool


def png(width, height, colour, rows, extra=b"", filters=None):
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[colour]
    raw, before = b"", bytes(width * channels)
    for y, row in enumerate(rows):
        kind = filters[y % len(filters)] if filters else 0
        line = bytearray(row)
        for i in range(len(row)):
            left = row[i - channels] if i >= channels else 0
            up = before[i]
            corner = before[i - channels] if i >= channels else 0
            if kind == 1:
                line[i] = (row[i] - left) & 255
            elif kind == 2:
                line[i] = (row[i] - up) & 255
            elif kind == 3:
                line[i] = (row[i] - (left + up) // 2) & 255
            elif kind == 4:
                p = left + up - corner
                a, b, c = abs(p - left), abs(p - up), abs(p - corner)
                line[i] = (row[i] - (left if a <= b and a <= c else up if b <= c else corner)) & 255
        raw += bytes([kind]) + bytes(line)
        before = row
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, colour, 0, 0, 0)) + extra
            + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def chunk(kind, body):
    return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))


def main():
    # A picture of every kind reads back as the same colours, whatever line filters wrote it.
    colours = [(255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 255), (16, 32, 48), (200, 100, 50)]
    rgb_rows = [bytes(v for x in range(6) for v in colours[(x + y) % 6]) for y in range(5)]
    for filters in (None, [1], [2], [3], [4], [0, 1, 2, 3, 4]):
        width, height, rows = tool.read_png(png(6, 5, 2, rgb_rows, filters=filters))
        assert (width, height) == (6, 5) and rows == rgb_rows, filters
    rgba_rows = [bytes(v for x in range(6) for v in colours[(x + y) % 6] + (255,)) for y in range(5)]
    assert tool.read_png(png(6, 5, 6, rgba_rows, filters=[4]))[2] == rgb_rows
    palette = bytes(v for c in colours for v in c)
    index_rows = [bytes((x + y) % 6 for x in range(6)) for y in range(5)]
    assert tool.read_png(png(6, 5, 3, index_rows, extra=chunk(b"PLTE", palette)))[2] == rgb_rows
    assert tool.read_png(png(2, 1, 0, [bytes((0, 200))]))[2] == [bytes((0, 0, 0, 200, 200, 200))]
    # What is see-through is drawn over white.
    assert tool.read_png(png(2, 1, 6, [bytes((255, 0, 0, 0, 0, 0, 0, 255))]))[2] == [bytes((255, 255, 255, 0, 0, 0))]
    assert tool.read_png(png(1, 1, 4, [bytes((0, 0))]))[2] == [bytes((255, 255, 255))]
    for wrong in (b"not a picture", png(6, 5, 3, index_rows)):
        try:
            tool.read_png(wrong)
            assert False
        except ValueError:
            pass
    # RGB565, low byte first.
    assert tool.rgb565([bytes((255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255))]) == bytes((0x00, 0xF8, 0xE0, 0x07, 0x1F, 0x00, 0xFF, 0xFF))

    # A folder of squares: each of the right size is written, the rest named and left out, the credit kept.
    with tempfile.TemporaryDirectory() as work:
        source, target = os.path.join(work, "in"), os.path.join(work, "out")
        square = [bytes(v for x in range(256) for v in ((x, y, (x + y) & 255))) for y in range(256)]
        for zoom, column, row, body in ((3, 4, 5, png(256, 256, 2, square, filters=[4])), (3, 4, 6, png(6, 5, 2, rgb_rows)),
                                        (3, 9, 0, png(256, 256, 2, square)), (3, 5, 1, b"junk"), (19, 0, 0, png(256, 256, 2, square))):
            os.makedirs(os.path.join(source, str(zoom), str(column)), exist_ok=True)
            with open(os.path.join(source, str(zoom), str(column), "%d.png" % row), "wb") as f:
                f.write(body)
        with open(os.path.join(source, "3", "4", "notes.txt"), "w") as f:
            f.write("not a square")
        made, refused = tool.convert(source, target, "  made-up map  ")
        assert made == 1 and len(refused) == 3, (made, refused)
        with open(os.path.join(target, "3", "4", "5.565"), "rb") as f:
            out = f.read()
        assert len(out) == 131072
        for x, y in ((0, 0), (255, 0), (10, 200), (255, 255)):
            want = (x & 0xF8) << 8 | (y & 0xFC) << 3 | ((x + y) & 255) >> 3
            assert struct.unpack_from("<H", out, (y * 256 + x) * 2)[0] == want
        assert not os.path.exists(os.path.join(target, "3", "9")) and not os.path.exists(os.path.join(target, "19"))
        with open(os.path.join(target, "credit.txt")) as f:
            assert f.read() == "made-up map\n"
    print("make squares: PNG of every usual kind read, squares written as RGB565, the wrong ones named and left out")


if __name__ == "__main__":
    main()
