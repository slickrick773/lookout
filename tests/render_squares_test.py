"""tools/render_squares.py: an OpenStreetMap extract in, the manager's dark squares out.

A made-up extract, written here: a few nodes within a degree of nought, a road, a pond, a park, a way
that is none of them and one that lies elsewhere. The drawing is tried only where pycairo is."""
import os
import re
import struct
import sys
import tempfile
import zlib

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))
try:
    import numpy as np
    import render_squares as tool
except ImportError:
    print("render squares test: no numpy here, not run")
    sys.exit(0)


def varint(n):
    n &= (1 << 64) - 1
    out = bytearray()
    while True:
        out.append(n & 0x7F | (0x80 if n > 0x7F else 0))
        n >>= 7
        if not n:
            return bytes(out)


def zigzag(n):
    return varint(n << 1 ^ n >> 63)


def field(number, value):
    if isinstance(value, int):
        return varint(number << 3) + varint(value)
    return varint(number << 3 | 2) + varint(len(value)) + value


def deltas(values):
    out, before = b"", 0
    for v in values:
        out += zigzag(v - before)
        before = v
    return out


def blob(kind, body, packed=True):
    inside = field(2, len(body)) + field(3, zlib.compress(body)) if packed else field(1, body)
    head = field(1, kind) + field(3, len(inside))
    return struct.pack(">I", len(head)) + head + inside


def extract(nodes, ways, relations=()):
    """nodes: (id, north, east). ways: (id, {key: value}, [node ids]). relations: (id, {key: value}, [way ids])."""
    strings = [b""]

    def text(s):
        s = s.encode()
        if s not in strings:
            strings.append(s)
        return strings.index(s)

    dense = (field(1, deltas([n[0] for n in nodes])) + field(8, deltas([round(n[1] * 1e7) for n in nodes]))
             + field(9, deltas([round(n[2] * 1e7) for n in nodes])))
    way_group = b""
    for number, tags, refs in ways:
        keys = b"".join(varint(text(k)) for k in tags)
        vals = b"".join(varint(text(v)) for v in tags.values())
        way_group += field(3, field(1, number) + field(2, keys) + field(3, vals) + field(8, deltas(refs)))
    relation_group = b""
    for number, tags, members in relations:
        keys = b"".join(varint(text(k)) for k in tags)
        vals = b"".join(varint(text(v)) for v in tags.values())
        roles = b"".join(varint(text("outer")) for _ in members)
        relation_group += field(4, field(1, number) + field(2, keys) + field(3, vals) + field(8, roles) + field(9, deltas(members))
                                + field(10, b"".join(varint(1) for _ in members)))
    table = b"".join(field(1, s) for s in strings)
    nodes_block = field(1, field(1, b"")) + field(2, field(2, dense))
    ways_block = field(1, table) + field(2, way_group)
    # The header says when the data was last brought up to date: 2026-12-20, in seconds.
    out = blob(b"OSMHeader", field(4, b"OsmSchema-V0.6") + field(32, 1797746400)) + blob(b"OSMData", nodes_block) + blob(b"OSMData", ways_block, packed=False)
    if relation_group:
        out += blob(b"OSMData", field(1, table) + field(2, relation_group))
    return out


def main():
    # Ways joined end to end, whichever way round each was drawn.
    closed, loose = tool.rings_of([np.array([1, 2, 3]), np.array([5, 4, 3]), np.array([5, 6, 1]), np.array([8, 9])])
    assert len(closed) == 1 and len(closed[0]) == 7 and closed[0][0] == closed[0][-1] and len(loose) == 1
    # A ring cut to a rectangle: a square half in it comes back as the half.
    cx, cy = tool.clip_ring(np.array([0.0, 10, 10, 0]), np.array([0.0, 0, 10, 10]), 5, -5, 20, 20)
    assert len(cx) == 4 and cx.min() == 5 and cx.max() == 10 and cy.min() == 0 and cy.max() == 10
    assert len(tool.clip_ring(np.array([0.0, 1, 1]), np.array([0.0, 0, 1]), 5, 5, 9, 9)[0]) == 0
    # The numbers' own reading.
    assert tool.varints(varint(0) + varint(1) + varint(300) + varint(2 ** 40 + 5)).tolist() == [0, 1, 300, 2 ** 40 + 5]
    assert tool.signed(tool.varints(zigzag(0) + zigzag(-1) + zigzag(7) + zigzag(-123456789012))).tolist() == [0, -1, 7, -123456789012]
    assert [(n, w, v if w == 0 else bytes(v)) for n, w, v in tool.fields(field(3, 9) + field(7, b"ab"))] == [(3, 0, 9), (7, 2, b"ab")]
    # What a way is drawn as.
    assert tool.kind_of({"highway": "residential"}) == (tool.K_ROAD, "residential") and tool.kind_of({"highway": "bus_stop"}) is None
    assert tool.kind_of({"natural": "water"})[0] == tool.K_WATER and tool.kind_of({"leisure": "park"})[0] == tool.K_GREEN
    assert tool.kind_of({"building": "yes"})[0] == tool.K_BUILDING and tool.kind_of({"building": "no"}) is None
    assert tool.kind_of({"railway": "rail"})[0] == tool.K_RAIL and tool.kind_of({"railway": "rail", "tunnel": "yes"}) is None
    assert tool.kind_of({"waterway": "river"}) == (tool.K_WATER_LINE, "river") and tool.kind_of({"name": "nothing"}) is None
    # A road's name as it is written, in letters that are the board's own; its ways end to end, whichever way round.
    assert tool.short("North Made-\u00fcp  Street") == "N MADE-UP ST" and tool.short("Street") == "STREET" and tool.short("\u5730") == ""
    with open(os.path.join(os.path.dirname(__file__), "..", "kit", "src", "font5x7.cpp")) as f:
        drawn = re.findall(r'"([.#]{5})"', f.read())
    assert len(drawn) == 665 and [int(d, 32) for d in tool.LETTERS] == [int(d.replace("#", "1").replace(".", "0"), 2) for d in drawn]
    assert tool.joined([[(1, 1), (2, 2)], [(9, 9), (8, 8)], [(3, 3), (2, 2)], [(0, 0), (1, 1)]]) == [[(3, 3), (2, 2), (1, 1), (0, 0)], [(8, 8), (9, 9)]]
    # Where things go agrees with the board's own arithmetic (tests/manager_map_test.cpp).
    x, y = tool.world(np.array([0.5]), np.array([0.5]), 10)
    assert abs(x[0] - 131436.089) < 0.01 and abs(y[0] - 130707.906) < 0.01
    assert tool.squares_of((0.49, 0.49, 0.51, 0.51), 10) == (513, 510, 513, 510)
    assert tool.rgb565(np.array([[[255, 0, 0], [0, 255, 0], [0, 0, 255], [255, 255, 255]]], np.uint8)) == bytes((0x00, 0xF8, 0xE0, 0x07, 0x1F, 0x00, 0xFF, 0xFF))

    box = (0.495, 0.495, 0.505, 0.505)
    nodes = [(10, 0.4990, 0.4960), (11, 0.4990, 0.5040),                                    # A road, west to east.
             (20, 0.5010, 0.4990), (21, 0.5010, 0.5010), (22, 0.5030, 0.5010), (23, 0.5030, 0.4990),   # A pond.
             (30, 0.4960, 0.4990), (31, 0.4960, 0.5010), (32, 0.4975, 0.5010), (33, 0.4975, 0.4990),   # A park.
             (40, 0.9000, 0.9000), (41, 0.9000, 0.9010),                                    # Elsewhere.
             # A lake held as a relation of two ways, one corner far outside the box, with an island in it.
             (50, 0.4962, 0.5020), (51, 0.5040, 0.5020), (52, 0.5040, 0.7000), (53, 0.4962, 0.7000),
             (60, 0.5000, 0.5030), (61, 0.5010, 0.5030), (62, 0.5010, 0.5040), (63, 0.5000, 0.5040),
             (70, 0.4955, 0.4955), (71, 0.4955, 0.4975)]                                    # The one end of a lake the extract has only a part of.
    ways = [(1, {"highway": "primary", "name": "MADE-UP ROAD"}, [10, 11]), (2, {"natural": "water"}, [20, 21, 22, 23, 20]),
            (3, {"leisure": "park"}, [30, 31, 32, 33, 30]), (4, {"barrier": "fence"}, [10, 20]), (5, {"highway": "primary"}, [40, 41]),
            (6, {"highway": "residential"}, [11, 40]),                                      # One end only in the box: not drawn.
            (7, {}, [50, 51, 52]), (8, {}, [52, 53, 50]), (9, {}, [60, 61, 62, 63, 60]), (10, {}, [70, 71])]
    relations = [(100, {"type": "multipolygon", "natural": "water"}, [7, 8, 9]), (101, {"type": "multipolygon", "natural": "water"}, [10, 999]),
                 (102, {"type": "route", "natural": "water"}, [7]), (103, {"type": "multipolygon", "landuse": "retail"}, [8])]
    with tempfile.TemporaryDirectory() as work:
        path = os.path.join(work, "made-up.osm.pbf")
        with open(path, "wb") as f:
            f.write(extract(nodes, ways, relations))
        read = tool.read_extract(path, box)
        assert tool.data_date(path) == "2026-12-20"
        assert sorted((k, d, len(lat)) for k, d, lat, lon in read.ways) == sorted(
            [(tool.K_ROAD, "primary", 2), (tool.K_WATER, "", 5), (tool.K_GREEN, "", 5), (tool.K_WATER_LINE, "shore", 2)]), read.ways
        # The lake: its outline joined from two ways and whole, far corner and all; its island a ring of its own.
        assert len(read.areas) == 1 and read.areas[0][0] == tool.K_WATER and sorted(len(lat) for lat, lon in read.areas[0][1]) == [5, 5]
        assert max(lon.max() for lat, lon in read.areas[0][1]) > 0.69 and read.partial == 1
        road = [w for w in read.ways if w[0] == tool.K_ROAD][0]
        assert abs(road[2][0] - 0.4990) < 1e-7 and abs(road[3][1] - 0.5040) < 1e-7
        try:
            import cairo  # noqa: F401
        except ImportError:
            print("render squares: the extract read; no pycairo here, so the drawing was not tried")
            return
        out = os.path.join(work, "out")
        total = tool.render(read, box, range(15, 17), out)
        first = tool.squares_of(box, 16)
        assert total == sum((tool.squares_of(box, z)[2] - tool.squares_of(box, z)[0] + 1) * (tool.squares_of(box, z)[3] - tool.squares_of(box, z)[1] + 1) for z in (15, 16))
        with open(os.path.join(out, "credit.txt")) as f:
            assert f.read() == tool.CREDIT + "\n" and len(tool.CREDIT) <= 39

        def colour_at(north, east, zoom=16):
            x, y = tool.world(np.array([north]), np.array([east]), zoom)
            column, row = int(x[0]) // 256, int(y[0]) // 256
            with open(os.path.join(out, str(zoom), str(column), "%d.565" % row), "rb") as f:
                data = f.read()
            assert len(data) == 131072
            return struct.unpack_from("<H", data, ((int(y[0]) - row * 256) * 256 + int(x[0]) - column * 256) * 2)[0]

        def as565(rgb):
            return (rgb[0] & 0xF8) << 8 | (rgb[1] & 0xFC) << 3 | rgb[2] >> 3

        assert colour_at(0.5020, 0.5000) == as565(tool.WATER) and colour_at(0.4968, 0.5000) == as565(tool.GREEN)
        assert colour_at(0.4990, 0.4963) == as565(tool.ROADS["primary"][1]) and colour_at(0.5045, 0.4955) == as565(tool.GROUND)
        assert colour_at(0.5020, 0.5000, 15) == as565(tool.WATER) and colour_at(0.4990, 0.4963, 15) == as565(tool.ROADS["primary"][1])
        # The road's name along it, in the middle: white letters, and nothing of them where the road has none.
        names = tool.names_at(read.roads, box, 16)
        placed = {n for square in names.values() for n in square}
        assert {n[0] for n in placed} == {"MADE-UP RD"} and not tool.names_at(read.roads, box, 12), placed
        across = [colour_at(0.4990 + up * 2e-6, 0.5000 + east * 1e-5) for up in range(-4, 5) for east in range(-40, 40)]
        assert across.count(0xFFFF) > 40 and as565(tool.NAME_EDGE) in across
        assert 0xFFFF not in [colour_at(0.5045, 0.4955 + east * 1e-5) for east in range(200)]
        # In the lake, on its island, and on the lake again at the box's far edge, squares away from its nearest corner.
        assert colour_at(0.5020, 0.5035) == as565(tool.WATER) and colour_at(0.5005, 0.5035) == as565(tool.GROUND)
        assert colour_at(0.4980, 0.5049) == as565(tool.WATER) and colour_at(0.5045, 0.5035) == as565(tool.GROUND)
        assert first[0] <= first[2]
        # The same squares as a map pack (tools/map_pack.py): its manifest says the box, the zooms and the data's day, and it checks whole.
        import map_pack
        pack, wrong = map_pack.make(out, "MADE-UP TOWN", tool.data_date(path), box, tool.STYLE, tool.CREDIT)
        assert wrong == [] and pack["squares"] == total and pack["zooms"] == [15, 16] and pack["source-date"] == "2026-12-20" and pack["credit"] == tool.CREDIT
        assert [w for _, _, _, w, _ in map_pack.look(out)] == [[]]
    print("render squares: a made-up extract read; its road, pond, park and a lake with an island drawn where they are, the rest left as ground")


if __name__ == "__main__":
    main()
