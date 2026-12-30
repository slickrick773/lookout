"""tools/make_cameras.py: extracts in, the board's file of mapped plate readers out. Made-up places within a degree or two of nought."""
import io
import math
import os
import struct
import sys
import tempfile
from contextlib import redirect_stdout

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))
sys.path.insert(0, os.path.dirname(__file__))
try:
    import numpy                                              # What reads an extract needs it.
except ImportError:
    print("make cameras test: no numpy here, not run")
    sys.exit(0)
import make_cameras as tool
import make_map
import map_pack
from render_squares_test import blob, deltas, field, varint, zigzag

READER = {"man_made": "surveillance", "surveillance:type": "ALPR"}
DAY = 86400


def extract(path, day, dense=(), alone=(), ways=(), offset=0):
    """Nodes as (id, north, east, {key: value}), ways as (id, {key: value}); `day` counted from 1970, or None for no date."""
    strings = [b""]

    def text(s):
        s = s.encode()
        if s not in strings:
            strings.append(s)
        return strings.index(s)

    def degrees(v):
        return round((v * 1e9 - offset) / 100)

    groups = []
    if dense:
        tags = b"".join(b"".join(varint(text(k)) + varint(text(v)) for k, v in n[3].items()) + b"\0" for n in dense)
        groups.append(field(2, field(1, deltas([n[0] for n in dense])) + field(8, deltas([degrees(n[1]) for n in dense]))
                            + field(9, deltas([degrees(n[2]) for n in dense])) + field(10, tags)))

    def words(tags):
        return field(2, b"".join(varint(text(k)) for k in tags)) + field(3, b"".join(varint(text(v)) for v in tags.values()))

    for number, north, east, tags in alone:
        numbers = [varint(n << 3) + zigzag(v) for n, v in ((1, number), (8, degrees(north)), (9, degrees(east)))]
        groups.append(field(1, numbers[0] + words(tags) + numbers[1] + numbers[2]))
    if ways:
        groups.append(b"".join(field(3, field(1, number) + words(tags) + field(8, deltas([1, 2]))) for number, tags in ways))
    body = field(1, b"".join(field(1, s) for s in strings)) + b"".join(field(2, g) for g in groups)
    if offset:
        body += field(19, offset) + field(20, offset)
    with open(path, "wb") as f:
        f.write(blob(b"OSMHeader", field(4, b"OsmSchema-V0.6") + (field(32, day * DAY + 60) if day is not None else b"")) + blob(b"OSMData", body))
    return path


def run(*argv):
    said = io.StringIO()
    with redirect_stdout(said):
        code = tool.main(argv)
    return code, said.getvalue()


def by_hand(data):
    """The file read again by its description alone: (lines, {key: [(x, y, kind, [bearings])]})."""
    lines = data[:512].decode("ascii").rstrip("\n").split("\n")
    said = dict(line.split("=", 1) for line in lines)
    cells, start = int(said["cells"]), 512 + (int(said["cells"]) * 12 + 511) // 512 * 512
    assert len(data) == start + int(said["cameras"]) * 16
    out = {}
    for i in range(cells):
        key, first, count = struct.unpack_from("<III", data, 512 + i * 12)
        rows = [struct.unpack_from("<II8B", data, start + j * 16) for j in range(first, first + count)]
        assert all(r[9] == 0 and set(r[4 + r[3]:9]) <= {255} for r in rows)
        out[key] = [(r[0], r[1], r[2], list(r[4:4 + r[3]])) for r in rows]
    return lines, out


def shares(north, east):
    """The map's formula as it is usually written, with a logarithm."""
    a = math.radians(north)
    return (east + 180) / 360 * 2 ** 32, (1 - math.log(math.tan(a) + 1 / math.cos(a)) / math.pi) / 2 * 2 ** 32


def directions():
    for text, want in (("0", [0]), ("90", [45]), ("73.5", [36]), ("360", [0]), ("361", [0]), ("359.9", [179]), ("-35", [162]), ("-90", [135]), ("+20", [10]),
                       ("0;73;146", [0, 36, 73]), ("236;160;93;308;33", [118, 80, 46, 154, 16]), ("280, 80", [140, 40]), (" 10 ; 20 ;", [5, 10]),
                       ("208-253", [115]), ("322-7", [172]), ("338-23", [0]), ("253-208", [115]), ("180-180", [90]), ("90-270", [90]), ("315-360", [168]),
                       ("30-100;257-327", [32, 146]), ("-20-20", [0]), ("10 - 30", [10]),
                       ("N", [0]), ("nne", [11]), ("NW", [157]), ("NNW", [168]), ("S;W", [90, 135]), ("NE-SE", [45]),
                       ("10;10;11;200", [5, 100]), ("2;4;6;8;10;12;14", [1, 2, 3, 4, 5]),
                       ("0-360", []), ("0-359", []), ("225240", []), ("900", []), ("", []), (";;", []), ("forward", []), ("north-ish", []), ("1e5", []), ("nan", []),
                       ("--5", []), ("5-", []), ("\u0663", []), ("9" * 500, []), ("forward;90;?", [45])):
        assert list(tool.bearings({"direction": text})) == want, (text, tool.bearings({"direction": text}))
        assert list(tool.bearings({"camera:direction": text})) == want
    assert tool.bearings({"direction": "90", "camera:direction": "180"}) == (45,)
    assert tool.bearings({"direction": "forward", "camera:direction": "180"}) == (90,) and tool.bearings({}) == ()
    for kind, so in (("ALPR", True), ("alpr", True), ("ALPR;camera", True), ("camera; Alpr ", True), ("camera", False), ("ALPR:camera", False), ("ALPRS", False)):
        assert tool.plate_reader({"man_made": "surveillance", "surveillance:type": kind}) == so
    assert not tool.plate_reader({"man_made": "monitoring_station", "surveillance:type": "ALPR"}) and not tool.plate_reader({"man_made": "surveillance"})


def places():
    for north, east in ((0, 0), (0.5, 0.5), (-1.25, 1.75), (60, -179.5), (-84.9, 179.9), (85, 0)):
        for got, want in zip(tool.share(north, east), shares(north, east)):
            assert abs(got - want) <= 1, (north, east)
    assert tool.share(90, 180) == tool.share(89, 180) == (0xFFFFFFFF, 0) and tool.share(-90, -180)[0] == 0


def main():
    directions()
    places()
    with tempfile.TemporaryDirectory() as work:
        out, card = os.path.join(work, "out"), os.path.join(work, "card")
        os.makedirs(os.path.join(card, "maps"))
        path, there = os.path.join(out, "cameras.cam"), os.path.join(card, "maps", "cameras.cam")
        one = extract(os.path.join(work, "one.pbf"), 20000,
                      dense=((5, 0.1, 0.1, {}), (7, 0.5, 0.5, dict(READER, direction="90")), (8, 0.5, 0.6, {"highway": "stop"}),
                             (9, 0.501, 0.5, dict(READER, **{"surveillance:type": "camera;alpr", "camera:direction": "S;W"})), (3, 1.0, 1.0, {}),
                             (11, 0.7, 0.7, {"man_made": "surveillance", "surveillance:type": "camera"}), (12, 0.8, 0.8, {"note": "ALPR"}),
                             (20, 1.5, 1.5, dict(READER, direction="10"))),
                      ways=((70, READER), (71, {"website": "a-word-with-alpr-in-it"})))
        # The second shares node 20 with the first, is newer and has it elsewhere; its nodes stand alone, its places have an offset.
        two = extract(os.path.join(work, "two.pbf"), 20003, offset=1000000000,
                      alone=((20, -1.5, 1.5, dict(READER, direction="200")), (21, 1.25, -1.75, READER), (22, 1.0, 1.0, {"highway": "stop"})))
        for given in ((one, two), (two, one)):
            code, said = run("MADE-UP LAND, SOUTH", *given, "--out", out)
            assert code == 0 and "4 plate readers, 3 with a direction, in 3 squares" in said and "1 mapped as ways" in said and "2024-10-04, read back" in said, said
            assert "MADE-UP LAND" not in said and "0.5" not in said, "a place was printed"
            assert os.listdir(out) == ["cameras.cam"]
        with open(path, "rb") as f:
            data = f.read()
        lines, squares = by_hand(data)
        assert lines == ["lookout-cameras=1", "source-date=2024-10-04", "area=MADE-UP LAND, SOUTH", "credit=(C) OPENSTREETMAP CONTRIBUTORS", "cells=3", "cameras=4"], lines
        assert list(squares) == sorted(squares) and len(data) == 512 + 512 + 4 * 16
        want = {}
        for north, east, looks in ((0.501, 0.5, [90, 135]), (0.5, 0.5, [45]), (-1.5, 1.5, [100]), (1.25, -1.75, [])):
            x, y = shares(north, east)
            want.setdefault(int(y / 2 ** 20) * 4096 + int(x / 2 ** 20), []).append((x, y, 1, looks))
        assert set(want) == set(squares)
        for key, rows in squares.items():
            assert len(rows) == len(want[key])
            for got, should in zip(rows, want[key]):          # The two in one square: the northern first.
                assert abs(got[0] - should[0]) <= 1 and abs(got[1] - should[1]) <= 1 and got[2:] == should[2:]
        assert tool.check(data)["cameras"] == "4"

        # A file that is not as it should be is told, wherever it is wrong.
        for at, byte in ((0, 88), (16, 50), (511, 65), (512, 255), (516, 1), (520, 9), (560, 1), (1023, 1), (1024 + 3, 0), (1024 + 9, 6), (1024 + 10, 200), (1024 + 15, 1)):
            wrong = bytearray(data)
            assert wrong[at] != byte
            wrong[at] = byte
            try:
                tool.check(bytes(wrong))
            except ValueError:
                continue
            assert False, "a changed byte at %d was not seen" % at
        for wrong in (data[:-1], data + b"\0", data[:300], b""):
            try:
                tool.check(wrong)
                assert False
            except ValueError:
                pass

        # A full index: no zeros after it, and many squares in order.
        full = tool.file_of("A", "2024-10-04", [(0.1 + i * 0.09, 0.1, ()) for i in reversed(range(128))])
        assert tool.check(full)["cells"] == "128" and len(full) == 512 + 1536 + 128 * 16 and list(by_hand(full)[1]) == sorted(by_hand(full)[1])

        # On a card, beside sixteen maps: it is not one of them.
        for i in range(map_pack.PACKS_MOST):
            open(os.path.join(card, "maps", "map-%d.map" % i), "w").close()
        code, said = run("MADE-UP LAND", one, "--card", card, "--out", out)
        assert code == 0 and "the same read back" in said and make_map.same(path, there) and len(os.listdir(os.path.join(card, "maps"))) == 17, said

        # What fails leaves the file and the card as they were.
        with open(path, "rb") as f:
            data = f.read()
        none = extract(os.path.join(work, "none.pbf"), 20000, dense=((1, 0.5, 0.5, {"note": "ALPR"}),))
        undated = extract(os.path.join(work, "undated.pbf"), None, dense=((1, 0.5, 0.5, READER),))
        cut, junk = os.path.join(work, "cut.pbf"), os.path.join(work, "junk.pbf")
        with open(one, "rb") as f:
            whole = f.read()
        with open(cut, "wb") as f:
            f.write(whole[:-40])
        with open(junk, "wb") as f:
            f.write(b"\0\0\0\7not an extract at all" * 9)
        for given, why in (((none,), "no plate reader is mapped"), ((undated,), "extract 1 does not say what day"), ((one, undated), "extract 2 does not say"),
                           ((cut,), "cut short"), ((junk,), "not made"), ((os.path.join(work, "absent.pbf"),), "not made")):
            code, said = run("MADE-UP LAND", *given, "--card", card, "--out", out)
            assert code == 1 and why in said, (why, said)
        code, said = run("MADE-UP LAND", one, "--card", os.path.join(work, "no-card"), "--out", out)
        assert code == 1 and "no card at" in said and "extract 1" not in said
        kept, make_map.same = make_map.same, lambda a, b: False
        code, said = run("MADE-UP LAND", two, "--card", card, "--out", os.path.join(work, "other"))
        make_map.same = kept
        assert code == 1 and "did not give back" in said
        for at in (path, there):
            with open(at, "rb") as f:
                assert f.read() == data
        assert os.listdir(out) == ["cameras.cam"] and len(os.listdir(os.path.join(card, "maps"))) == 17
        for bad in ((), ("A",), ("", one), ("A" * 40, one), ("\u00c9TAT", one), ("A", one, "--card"), ("A", one, "--box")):
            try:
                run(*bad)
                assert False, bad
            except SystemExit:
                pass
    print("make cameras: nodes dense and alone, a border's once, directions in every form, the file as its form says and read back, a card full of maps; what fails leaves what was there")


if __name__ == "__main__":
    main()
