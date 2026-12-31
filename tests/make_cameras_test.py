"""tools/make_cameras.py: extracts in, the board's file of mapped plate readers, police cameras and city cameras out. Made-up places within a degree or two of nought."""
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
POLICE = {"man_made": "surveillance", "surveillance:type": "camera", "operator": "Made-up Town Police Department"}
CITY = {"man_made": "surveillance", "surveillance:type": "camera", "operator": "City of Example"}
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
    """The file read again by its description alone: (lines, {key: [(x, y, kind, [bearings])]}), and the same of its second part."""
    lines = data[:512].decode("ascii").rstrip("\n").split("\n")
    said = dict(line.split("=", 1) for line in lines)

    def part(at, cells, cameras):
        start, out = at + (cells * 12 + 511) // 512 * 512, {}
        for i in range(cells):
            key, first, count = struct.unpack_from("<III", data, at + i * 12)
            rows = [struct.unpack_from("<II8B", data, start + j * 16) for j in range(first, first + count)]
            assert all(r[9] == 0 and set(r[4 + r[3]:9]) <= {255} for r in rows)
            out[key] = [(r[0], r[1], r[2], list(r[4:4 + r[3]])) for r in rows]
        return start + cameras * 16, out

    end, out = part(512, int(said["cells"]), int(said["cameras"]))
    if "other-cells" in said:
        end, more = part((end + 511) // 512 * 512, int(said["other-cells"]), int(said["police"]) + int(said["unconfirmed"]))
        out = (out, more)
    assert len(data) == end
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
    for tags, kind in ((READER, 1), (POLICE, 2), (dict(READER, operator="Made-up Police"), 1), (dict(POLICE, **{"surveillance:type": "camera;ALPR"}), 1),
                       (dict(POLICE, operator="MADE-UP POLICE"), 2), (dict(POLICE, operator="A Shop"), 0), (dict(POLICE, operator="Policeman's Rest"), 0),
                       (dict(POLICE, **{"surveillance:type": "guard"}), 0), (dict(POLICE, **{"surveillance:type": "gunshot_detector"}), 0),
                       ({"man_made": "surveillance", "operator": "Made-up Police"}, 2), ({"man_made": "surveillance", "surveillance:type": "camera"}, 0),
                       ({"man_made": "mast", "operator": "Made-up Police"}, 0), ({}, 0)):
        assert tool.kind_of(tags) == kind, tags
    # A town, a city, a village or a county itself, by its name, or by a name with such a word where it is said to be government.
    government, private = {"operator:type": "government"}, {"operator:type": "private"}
    for name, bare, governs in (("City of Example", 4, 4), ("city of example", 4, 4), ("The City of Example", 4, 4), ("Town of Example", 4, 4), ("Village of Example", 4, 4), ("County of Example", 4, 4),
                                ("City and County of Example", 4, 4), ("Township of Example", 4, 4), ("City of Example Parks Department", 4, 4), ("City of Example Police", 2, 2), ("Example Police;City of Example", 2, 2),
                                ("Example County", 0, 4), ("Example City", 0, 4), ("Example Village Hall", 0, 4), ("Example Township", 0, 4),
                                ("Example Department of Transportation", 0, 0), ("Example State Highway Department", 0, 0), ("State of Example", 0, 0), ("Example DOT", 0, 0), ("Example County State Office", 0, 0),
                                ("City of Example Department of Transportation", 0, 0), ("City of Example Traffic", 0, 0), ("Example County Highway Department", 0, 0), ("Example County Road Commission", 0, 0),
                                ("City of Example Public Schools", 0, 0), ("Village of Example Homeowners Association", 0, 0), ("City of Example Hospital", 0, 0),
                                # A toll road's is not the town's; a town whose name begins so is a town. A college with a city's name is not the city; a town named for one is.
                                ("City of Example Toll Bridge", 0, 0), ("Example County Tolls", 0, 0), ("Example County Tollway", 0, 0), ("City of Example Tollways", 0, 0),
                                ("Example County Tollroad", 0, 0), ("Example County Tollbridge", 0, 0), ("County of Example Tollroad Authority", 0, 0), ("City of Example Tollbooths", 0, 0),
                                ("City of Example Tollgate", 0, 0), ("City of Example Tollplaza", 0, 0),
                                ("Town of Tollbury", 4, 4), ("City of Tollford", 4, 4), ("Tollbury County", 0, 4),
                                ("Example City University", 0, 0), ("City University of Example", 0, 0), ("City Colleges of Example", 0, 0), ("Example County College", 0, 0),
                                ("City Universities of Example", 0, 0), ("City of College Example", 4, 4), ("Village of University Example", 4, 4),
                                ("Example Capacity", 0, 0), ("A City Shop", 0, 4), ("City Shop", 0, 4), ("Example Ofcity", 0, 0), ("Example", 0, 0), ("City of ", 0, 4), ("", 0, 0)):
        tags = dict(CITY, operator=name)
        assert (tool.kind_of(tags), tool.kind_of(dict(tags, **government))) == (bare, governs), name
        assert tool.kind_of(dict(tags, **private)) == (2 if bare == 2 else 0) and tool.kind_of(dict(tags, **{"operator:type": "public"})) == bare, name
    for more, kind in (({"surveillance": "traffic"}, 0), ({"surveillance:zone": "traffic"}, 0), ({"surveillance:zone": "town; Traffic"}, 0), ({"surveillance": "public", "surveillance:zone": "town"}, 4),
                       ({"surveillance:type": "guard"}, 0), ({"surveillance:type": "ALPR"}, 1), ({"surveillance:type": "camera;ALPR", "surveillance": "traffic"}, 1), ({"man_made": "mast"}, 0)):
        assert tool.kind_of(dict(CITY, **more)) == kind, more
    assert tool.kind_of(dict(POLICE, surveillance="traffic")) == 2   # The police's as ever.
    assert not tool.plate_reader({"man_made": "monitoring_station", "surveillance:type": "ALPR"}) and not tool.plate_reader({"man_made": "surveillance"})


def places():
    for north, east in ((0, 0), (0.5, 0.5), (-1.25, 1.75), (60, -179.5), (-84.9, 179.9), (85, 0)):
        for got, want in zip(tool.share(north, east), shares(north, east)):
            assert abs(got - want) <= 1, (north, east)
    assert tool.share(90, 180) == tool.share(89, 180) == (0xFFFFFFFF, 0) and tool.share(-90, -180)[0] == 0


def refused(make, *said):
    try:
        make()
    except ValueError as error:
        assert all(word in str(error) for word in said), error
        return
    assert False, "taken"


def others(work):
    """Police cameras, and spots a list says one was bought for: a part of the file of their own, after the readers'."""
    out = os.path.join(work, "others")
    path, listed = os.path.join(out, "cameras.cam"), os.path.join(work, "spots.csv")
    town = extract(os.path.join(work, "town.pbf"), 20000,
                   dense=((1, 0.5, 0.5, dict(READER, direction="90")), (2, 0.501, 0.5, POLICE), (3, 0.502, 0.5, dict(POLICE, direction="180")),
                          (4, 0.503, 0.5, dict(POLICE, operator="A Shop")), (5, 0.9, 0.9, POLICE)), ways=((9, POLICE),))
    plain = extract(os.path.join(work, "plain.pbf"), 20000, dense=((1, 0.5, 0.5, dict(READER, direction="90")),))

    def made(*argv):
        code, said = run("MADE-UP TOWN", *argv, "--out", out)
        assert code == 0, said
        with open(path, "rb") as f:
            return said, f.read()

    # 40 m is 0.00036 of a degree here. By a reader, by a police camera, by a spot taken already: left out. Just past it: in.
    with open(listed, "w") as f:
        f.write("\ufefflatitude,longitude,what\n0.5003,0.5,\"a, b\"\n0.5010,0.50035\n\n0.504,0.5\n0.5042,0.5\n0.5005,0.5\n-0.3, 0.25 ,x\n")
    said, data = made(town, "--spots", listed)
    assert "1 plate readers, 3 police cameras and 0 city cameras, and 1 mapped as ways" in said and "6 spots, 3 of them at a camera or at another spot" in said, said
    assert "3 police cameras, 0 city cameras, 3 spots not confirmed" in said and "0.5" not in said and "0.25" not in said, said
    lines, (readers, more) = by_hand(data)
    assert lines[4:] == ["cells=1", "cameras=1", "other-cells=3", "police=3", "unconfirmed=3"], lines
    assert [r[2:] for rows in readers.values() for r in rows] == [(1, [45])]
    want = [(0.9, 0.9, 2, []), (0.501, 0.5, 2, []), (0.502, 0.5, 2, [90]), (0.504, 0.5, 3, []), (0.5005, 0.5, 3, []), (-0.3, 0.25, 3, [])]
    got = [r for rows in more.values() for r in rows]
    assert list(more) == sorted(more) and len(got) == len(want)
    for north, east, kind, looks in want:
        x, y = shares(north, east)
        assert any(abs(r[0] - x) <= 1 and abs(r[1] - y) <= 1 and r[2:] == (kind, looks) for r in got), (north, east)
    # What a board from before this reads of it is the file as it was: the same index and records in the same place, and its end inside the file.
    _, old = made(plain)
    assert by_hand(old)[0][4:] == ["cells=1", "cameras=1"] and data[512:1024 + 16] == old[512:] and len(data) > len(old) == 1024 + 16
    assert data.startswith(old[:512].rstrip(b"\n") + b"\n")
    # Wrong anywhere in the second part, or in what lies before it, it is told.
    second = (1024 + 16 + 511) // 512 * 512
    for at, byte in ((1024 + 20, 1), (second, 255), (second + 8, 9), (second + 40, 1), (second + 512 + 8, 1), (second + 512 + 8, 3), (second + 512 + 15, 1)):
        wrong = bytearray(data)
        assert wrong[at] != byte
        wrong[at] = byte
        refused(lambda: tool.check(bytes(wrong)), "not as the file should be")
    for wrong in (data[:-16], data + b"\0" * 16, data[:1024 + 16], data.replace(b"police=3", b"police=2"), data.replace(b"police=3\nunconfirmed=3", b"police=4\nunconfirmed=2")):
        refused(lambda: tool.check(wrong), "not as the file should be")
    # Police cameras alone are a list too, and spots alone are not: something must be mapped.
    said, data = made(extract(os.path.join(work, "police.pbf"), 20000, alone=((2, 0.501, 0.5, POLICE),)))
    assert by_hand(data)[0][4:] == ["cells=0", "cameras=0", "other-cells=1", "police=1", "unconfirmed=0"] and "0 plate readers" in said
    code, said = run("A", extract(os.path.join(work, "bare.pbf"), 20000, dense=((1, 0.5, 0.5, dict(POLICE, operator="A Shop")),)), "--spots", listed, "--out", out)
    assert code == 1 and "no plate reader, police camera or city camera" in said
    # City cameras: counted apart, and in the file of the police cameras' kind. A spot at one is that camera; a border's is counted once, as the newer has it.
    with open(listed, "w") as f:
        f.write("0.6002,0.6\n0.7,0.6\n")
    one = extract(os.path.join(work, "one.pbf"), 20000, dense=((1, 0.5, 0.5, READER), (2, 0.501, 0.5, POLICE), (3, 0.6, 0.6, CITY), (4, 0.61, 0.6, dict(CITY, operator="Town of Example")),
                                                              (5, 0.62, 0.6, dict(CITY, **{"surveillance:zone": "traffic"}))), ways=((9, CITY),))
    two = extract(os.path.join(work, "two.pbf"), 20003, alone=((4, 0.61, 0.6, dict(CITY, operator="Example Police")), (6, 0.63, 0.6, dict(CITY, operator="Example County", **{"operator:type": "government"}))))
    said, data = made(one, two, "--spots", listed)
    assert "1 plate readers, 1 police cameras and 2 city cameras, and 1 mapped as ways" in said and "0 plate readers, 1 police cameras and 1 city cameras, and 0 mapped" in said, said
    assert "2 police cameras, 2 city cameras, 1 spots not confirmed" in said and "Example" not in said, said
    lines, (_, more) = by_hand(data)
    assert lines[7:] == ["police=4", "unconfirmed=1"] and sorted(r[2] for rows in more.values() for r in rows) == [2, 2, 2, 2, 3], lines
    said, data = made(extract(os.path.join(work, "city.pbf"), 20000, dense=((3, 0.6, 0.6, CITY),)))
    assert by_hand(data)[0][4:] == ["cells=0", "cameras=0", "other-cells=1", "police=1", "unconfirmed=0"] and "0 police cameras, 1 city cameras" in said
    # A list that is not one: said by its line, and never what is on it.
    for text, why in (("0.5,0.5\nhere,0.25\n", "line 2"), ("words\n0.5,0.5\n0.25\n", "line 3"), ("0.5;0.25\n0.5,0.5\n", "line 1"), ("91,0.5\n", "line 1"), ("0.5,0.5\n0.25,181\n", "line 2"), ("0.5,0.5\nnan,0.25\n", "line 2"), ("a,b\n", "no place in it"), ("", "no place in it")):
        with open(listed, "w") as f:
            f.write(text)
        code, said = run("A", town, "--spots", listed, "--out", out)
        assert code == 1 and why in said and "0.25" not in said and "here" not in said, (text, said)
    code, said = run("A", town, "--spots", os.path.join(work, "absent.csv"), "--out", out)
    assert code == 1 and "extract 1" not in said

    def spots(text):
        with open(listed, "w", newline="") as f:
            f.write(text)
        return tool.spots_in(listed)
    # A first line with a number in it may be a place, however it is written: refused by its number and with the reason, never passed by. Words are a heading.
    for first in ("(0.501, 0.502)", "N 0.501, E 0.502", "corner of First and Main,0.501,0.502", "\"0.501, 0.502\"", "place 1", "lat 0.501,0.502"):
        refused(lambda: spots(first + "\n0.507,0.498\n0.51,0.52\n"), "line 1 of the list has a number in it but is not a latitude, a comma and a longitude. If it is a heading, take it out")
    for first in ("latitude,longitude,note", "Places, bought", "\"latitude\",\"longitude\"", ""):
        assert spots(first + "\n0.507,0.498\n0.51,0.52\n") == [(0.507, 0.498), (0.51, 0.52)], first
    # A quotation mark never closed is that line's alone: the places after it are taken, and a line that is none is named.
    for end in ("\n", "\r\n", "\r"):
        assert spots(end.join(("0.501,0.502,\"by the library", "0.507,0.498,\"a, b\"", "0.51,0.52", ""))) == [(0.501, 0.502), (0.507, 0.498), (0.51, 0.52)]
    refused(lambda: spots("0.501,0.502,\"by the library\nand the park\"\n0.507,0.498\n"), "line 2 of the list")
    refused(lambda: spots("0.501,0.502\n\"0.507,0.498\n0.51,0.52\n"), "line 2 of the list")
    # Near by hand, either side of the equator and of nought east, across the squares it looks in.
    for north in (0.5, -0.5, 0.9995, -0.0001):
        for east in (0.5, -0.0001, 0.9999):
            near = tool.Near()
            near.add((north, east))
            step = 1 / 111320
            for metres, there in ((39, True), (41, False)):
                assert near.has((north + metres * step, east)) == there and near.has((north - metres * step, east)) == there
                assert near.has((north, east - metres * step / math.cos(math.radians(north)))) == there


def guide():
    """The guide names the marks as the pages do, and says what marks too close together look like."""
    with open(os.path.join(os.path.dirname(__file__), "..", "docs", "MAPS.md"), encoding="utf-8") as f:
        text = f.read()
    for words in ("| Solid triangle, point down | A camera run by a police department, or by a town, city, village or county itself.", "| Diamond with a solid middle | A plate reader and a police or city camera on one pole, or too close together to draw apart",
                  "A question mark too close to a camera's mark is not drawn until you come closer"):
        assert words in text, words
    assert "Both on one pole" not in text


def main():
    guide()
    directions()
    places()
    with tempfile.TemporaryDirectory() as work:
        others(work)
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
        full = tool.file_of("A", "2024-10-04", [(0.1 + i * 0.09, 0.1, (), 1) for i in reversed(range(128))])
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
        for given, why in (((none,), "no plate reader, police camera or city camera is mapped"), ((undated,), "extract 1 does not say what day"), ((one, undated), "extract 2 does not say"),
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
        for bad in ((), ("A",), ("", one), ("A" * 40, one), ("\u00c9TAT", one), ("A", one, "--card"), ("A", one, "--box"), ("A" + one, "--out", out)):
            try:
                run(*bad)
                assert False, bad
            except SystemExit as why:                         # A slip is told as one, in two lines; all it can do is for who asks.
                assert why.code == (tool.WRONG_CALL if bad else tool.__doc__) and tool.WRONG_CALL.count("\n") == 1, bad
    print("make cameras: nodes dense and alone, a border's once, directions in every form, police cameras, city cameras and unconfirmed spots in a part of their own, the file as its form says and read back, a card full of maps; what fails leaves what was there")


if __name__ == "__main__":
    main()
