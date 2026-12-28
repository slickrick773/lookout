#!/usr/bin/env python3
"""Draw the manager's map squares from OpenStreetMap data, in a dark style that sits under its trail.

    render_squares.py EXTRACT.osm.pbf OUT --box SOUTH WEST NORTH EAST [--zooms 11-16] [--preview DIR]
                      [--pack "NAME" [--source-date YYYY-MM-DD]]

EXTRACT is an OpenStreetMap extract in its PBF form, as regional download sites give it. OUT gets
<zoom>/<column>/<row>.565 for every square the box touches at each zoom, in the form
src/manager_map.h reads (256 by 256, RGB565, low byte first, no header), and credit.txt. Copy OUT
to the card as its maps folder. With --preview the same squares are also written as PNG, to look at.

With --pack OUT is made a map pack (tools/map_pack.py): its pack.txt says the name given, the box,
the zooms and the day the data is from, which is the extract's own if its header says one and
--source-date otherwise. OUT then goes on the card as a folder of its own inside maps, beside others.

Drawn: water, parks and woods, buildings from zoom 16, railways, and roads by their class; water
and green held as relations of several outlines too (the largest lakes and widest rivers are so),
with their islands left out of them. A relation the extract holds only part of cannot be filled:
its shore is drawn as a line, and how many there were is said. Not drawn: any name. Nothing is
fetched; the extract is only read, three times over.

OpenStreetMap's data is under the Open Database Licence: squares made from it may be kept and
shown with its credit, which this writes and the page shows.

Needs numpy and pycairo beside the standard library.
"""
import math
import os
import struct
import sys
import time
import zlib

import numpy as np

SIDE = 256
DEEPEST = 18
CREDIT = "(C) OPENSTREETMAP CONTRIBUTORS"
STYLE = "LOOKOUT DARK 1"                                       # What a pack says of how it is drawn; a new number when the look changes.
FURTHEST = 85.05112878                                         # Degrees north or south where the map ends.

# ---- The style. Dark ground a shade off the page's own, so a square is told from no square.
GROUND = (0x16, 0x1B, 0x21)
WATER = (0x10, 0x2C, 0x42)
GREEN = (0x16, 0x2A, 0x1E)
BUILDING = (0x20, 0x27, 0x2F)
RAIL = (0x4A, 0x40, 0x52)
# Roads: class, colour, and width in pixels at zoom 14 (half as wide two zooms out, twice as wide two zooms in).
ROADS = {
    "motorway": (0, (0xA8, 0x7C, 0x3C), 3.2), "trunk": (0, (0xA8, 0x7C, 0x3C), 2.8),
    "motorway_link": (1, (0x8A, 0x68, 0x38), 1.6), "trunk_link": (1, (0x8A, 0x68, 0x38), 1.6),
    "primary": (2, (0x9A, 0x9C, 0x9A), 2.4), "primary_link": (2, (0x9A, 0x9C, 0x9A), 1.4),
    "secondary": (3, (0x7C, 0x82, 0x88), 2.0), "secondary_link": (3, (0x7C, 0x82, 0x88), 1.2),
    "tertiary": (4, (0x62, 0x6A, 0x72), 1.6), "tertiary_link": (4, (0x62, 0x6A, 0x72), 1.0),
    "residential": (5, (0x48, 0x50, 0x5A), 1.2), "unclassified": (5, (0x48, 0x50, 0x5A), 1.2),
    "living_street": (5, (0x48, 0x50, 0x5A), 1.0),
    "service": (6, (0x36, 0x3D, 0x46), 0.7), "track": (6, (0x36, 0x3D, 0x46), 0.6),
}
# The shallowest zoom a road class is drawn at.
ROAD_FROM = {0: 0, 1: 11, 2: 0, 3: 11, 4: 12, 5: 14, 6: 15}
BUILDINGS_FROM = 16
GREEN_TAGS = {("leisure", "park"), ("leisure", "nature_reserve"), ("leisure", "golf_course"), ("leisure", "pitch"), ("landuse", "forest"),
              ("landuse", "grass"), ("landuse", "meadow"), ("landuse", "cemetery"), ("landuse", "recreation_ground"), ("natural", "wood"),
              ("natural", "scrub"), ("natural", "grassland")}
WATER_TAGS = {("natural", "water"), ("waterway", "riverbank"), ("landuse", "reservoir"), ("landuse", "basin")}
WATER_LINES = {"river": 2.4, "canal": 1.6, "stream": 0.8, "shore": 1.0}   # "shore": the edge of water that could not be filled.

# Kinds of thing kept, in the order they are drawn.
K_GREEN, K_WATER, K_WATER_LINE, K_BUILDING, K_RAIL, K_ROAD = range(6)


# ---- Reading the extract. Protocol buffers by hand: the few fields wanted, and no more.
def fields(data):
    """(number, wire type, value) for each field of one message. Bytes for type 2, a number otherwise."""
    at, end = 0, len(data)
    while at < end:
        key = shift = 0
        while True:
            b = data[at]
            at += 1
            key |= (b & 0x7F) << shift
            if b < 128:
                break
            shift += 7
        number, wire = key >> 3, key & 7
        if wire == 0:
            value = shift = 0
            while True:
                b = data[at]
                at += 1
                value |= (b & 0x7F) << shift
                if b < 128:
                    break
                shift += 7
            yield number, wire, value
        elif wire == 2:
            length = shift = 0
            while True:
                b = data[at]
                at += 1
                length |= (b & 0x7F) << shift
                if b < 128:
                    break
                shift += 7
            yield number, wire, data[at:at + length]
            at += length
        elif wire == 5:
            yield number, wire, data[at:at + 4]
            at += 4
        elif wire == 1:
            yield number, wire, data[at:at + 8]
            at += 8
        else:
            raise ValueError("a wire type this does not read")


def varints(data):
    """Every varint in `data`, as unsigned 64-bit, all at once."""
    a = np.frombuffer(data, np.uint8)
    if not len(a):
        return np.zeros(0, np.uint64)
    ends = np.flatnonzero(a < 128)
    starts = np.empty_like(ends)
    starts[0] = 0
    starts[1:] = ends[:-1] + 1
    place = np.arange(len(a)) - np.repeat(starts, ends - starts + 1)
    return np.add.reduceat((a & 0x7F).astype(np.uint64) << (7 * place).astype(np.uint64), starts)


def signed(values):
    """Zigzag varints as signed numbers."""
    return (values >> np.uint64(1)).astype(np.int64) ^ -(values & np.uint64(1)).astype(np.int64)


def blocks(path):
    """Each data block of the file, unpacked."""
    with open(path, "rb") as f:
        while True:
            head = f.read(4)
            if len(head) < 4:
                return
            kind, size = None, 0
            for number, _, value in fields(f.read(struct.unpack(">I", head)[0])):
                if number == 1:
                    kind = bytes(value)
                elif number == 3:
                    size = value
            blob = f.read(size)
            if kind != b"OSMData":
                continue
            raw = None
            for number, _, value in fields(blob):
                if number == 1:
                    raw = bytes(value)
                elif number == 3:
                    raw = zlib.decompress(value)
                elif number in (4, 5, 6, 7):
                    raise ValueError("the extract is packed in a way this does not read (only zlib is)")
            if raw is not None:
                yield raw


def data_date(path):
    """The day the extract's data is from, as its header says (the time it was last brought up to date), or None."""
    with open(path, "rb") as f:
        head = f.read(4)
        if len(head) < 4:
            return None
        kind, size = None, 0
        for number, _, value in fields(f.read(struct.unpack(">I", head)[0])):
            if number == 1:
                kind = bytes(value)
            elif number == 3:
                size = value
        if kind != b"OSMHeader":
            return None
        raw = None
        for number, _, value in fields(f.read(size)):
            if number == 1:
                raw = bytes(value)
            elif number == 3:
                raw = zlib.decompress(value)
    for number, wire, value in fields(raw or b""):
        if number == 32 and wire == 0 and 0 < value < 1 << 40:
            return time.strftime("%Y-%m-%d", time.gmtime(value))
    return None


def kind_of(tags):
    """What a way with these tags is drawn as: (kind, detail), or None for not at all."""
    road = tags.get("highway")
    if road in ROADS and tags.get("area") != "yes":
        return K_ROAD, road
    if tags.get("railway") in ("rail", "light_rail", "subway", "tram") and tags.get("tunnel") != "yes":
        return K_RAIL, ""
    if tags.get("waterway") in WATER_LINES:
        return K_WATER_LINE, tags["waterway"]
    for pair in tags.items():
        if pair in WATER_TAGS:
            return K_WATER, ""
        if pair in GREEN_TAGS:
            return K_GREEN, ""
    if "building" in tags and tags["building"] != "no":
        return K_BUILDING, ""
    return None


WANTED_KEYS = {b"highway", b"railway", b"waterway", b"natural", b"landuse", b"leisure", b"building", b"area", b"tunnel"}


class Extract:
    """What is drawn: `ways` as (kind, detail, latitudes, longitudes); `areas` as (kind, rings), each ring
    (latitudes, longitudes), filled where an odd number of rings cover; and how many relations were only partly there."""
    def __init__(self):
        self.ways, self.areas, self.partial = [], [], 0


def relations_wanted(path):
    """{relation: (kind, [way ids])} for water and green held as several outlines."""
    found = {}
    for raw in blocks(path):
        strings, groups = None, []
        for number, _, value in fields(raw):
            if number == 1:
                strings = [bytes(v) for n, _, v in fields(value) if n == 1]
            elif number == 2 and len(value) and value[0] >> 3 == 4:
                groups.append(value)
        for group in groups:
            for number, _, value in fields(group):
                if number != 4:
                    continue
                part = {n: v for n, _, v in fields(value) if n in (1, 2, 3, 9, 10)}
                if 2 not in part or 9 not in part or 10 not in part:
                    continue
                tags = {strings[k].decode("utf-8", "replace"): strings[v].decode("utf-8", "replace")
                        for k, v in zip(varints(part[2]).tolist(), varints(part[3]).tolist())}
                if tags.get("type") != "multipolygon":
                    continue
                what = kind_of(tags)
                if not what or what[0] not in (K_WATER, K_GREEN):
                    continue
                members = np.cumsum(signed(varints(part[9])))
                found[part[1]] = (what[0], members[varints(part[10]) == 1].tolist())
    return found


def rings_of(chains):
    """Joins ways end to end by their node numbers. Returns (closed rings, what could not be closed), each a list
    of arrays of node numbers."""
    left = [c for c in chains if len(c) >= 2]
    closed, open_ = [], []
    while left:
        ring = left.pop()
        grew = True
        while ring[0] != ring[-1] and grew:
            grew = False
            for i, other in enumerate(left):
                if other[0] == ring[-1]:
                    ring = np.concatenate([ring, other[1:]])
                elif other[-1] == ring[-1]:
                    ring = np.concatenate([ring, other[-2::-1]])
                elif other[-1] == ring[0]:
                    ring = np.concatenate([other, ring[1:]])
                elif other[0] == ring[0]:
                    ring = np.concatenate([other[::-1], ring[1:]])
                else:
                    continue
                del left[i]
                grew = True
                break
        (closed if ring[0] == ring[-1] and len(ring) >= 4 else open_).append(ring)
    return closed, open_


def read_extract(path, box, margin=0.02, said=None):
    """What there is to draw that touches `box` (south, west, north, east): an Extract.

    Nodes come before ways in an extract, so one pass does for the ways: the nodes inside the box and a margin are
    kept, then each wanted way that has two or more of them, cut where it leaves the margin. Relations take a pass
    before, to learn which ways are theirs, and one after, for the nodes of theirs that lie outside the box: a lake
    is filled from its whole outline, wherever that runs."""
    south, west, north, east = box[0] - margin, box[1] - margin, box[2] + margin, box[3] + margin
    relations = relations_wanted(path)
    member = set()
    for _, way_ids in relations.values():
        member.update(way_ids)
    member_refs, member_near = {}, set()
    if said:
        said("%d relations of water or green, of %d ways" % (len(relations), len(member)))
    ids, lats, lons = [], [], []
    ordered = None
    ways = []
    seen = 0
    for raw in blocks(path):
        strings, groups, granularity, lat_offset, lon_offset = None, [], 100, 0, 0
        for number, _, value in fields(raw):
            if number == 1:
                strings = [bytes(v) for n, _, v in fields(value) if n == 1]
            elif number == 2:
                groups.append(value)
            elif number == 17:
                granularity = value
            elif number == 19:
                lat_offset = value - (1 << 64) if value >> 63 else value
            elif number == 20:
                lon_offset = value - (1 << 64) if value >> 63 else value
        wanted = None
        for group in groups:
            for number, _, value in fields(group):
                if number == 2:                                 # Dense nodes.
                    part = {n: v for n, _, v in fields(value) if n in (1, 8, 9)}
                    node = np.cumsum(signed(varints(part[1])))
                    lat = (lat_offset + granularity * np.cumsum(signed(varints(part[8])))) * 1e-9
                    lon = (lon_offset + granularity * np.cumsum(signed(varints(part[9])))) * 1e-9
                    keep = (lat >= south) & (lat <= north) & (lon >= west) & (lon <= east)
                    if keep.any():
                        ids.append(node[keep])
                        lats.append(lat[keep])
                        lons.append(lon[keep])
                    seen += len(node)
                elif number == 1:                               # A node by itself: rare, and read the slow way.
                    part = {n: v for n, _, v in fields(value) if n in (1, 8, 9)}
                    one = [int(signed(np.array([part[n]], np.uint64))[0]) for n in (1, 8, 9)]
                    lat, lon = (lat_offset + granularity * one[1]) * 1e-9, (lon_offset + granularity * one[2]) * 1e-9
                    if south <= lat <= north and west <= lon <= east:
                        ids.append(np.array([one[0]], np.int64))
                        lats.append(np.array([lat]))
                        lons.append(np.array([lon]))
                elif number == 3:                               # A way.
                    if ordered is None:
                        all_ids = np.concatenate(ids) if ids else np.zeros(0, np.int64)
                        order = np.argsort(all_ids, kind="stable")
                        ordered = (all_ids[order], (np.concatenate(lats) if lats else np.zeros(0))[order],
                                   (np.concatenate(lons) if lons else np.zeros(0))[order])
                        if said:
                            said("%d nodes read, %d in the box" % (seen, len(all_ids)))
                    if wanted is None:
                        wanted = {i for i, s in enumerate(strings) if s in WANTED_KEYS}
                    keys = vals = refs = number_of = None
                    for n, _, v in fields(value):
                        if n == 1:
                            number_of = v
                        elif n == 2:
                            keys = v
                        elif n == 3:
                            vals = v
                        elif n == 8:
                            refs = v
                    if refs is not None and number_of in member:   # One of a relation's outlines: kept whole, by node number.
                        nodes = np.cumsum(signed(varints(refs)))
                        member_refs[number_of] = nodes
                        if len(ordered[0]):
                            at = np.minimum(np.searchsorted(ordered[0], nodes), len(ordered[0]) - 1)
                            if (ordered[0][at] == nodes).any():
                                member_near.add(number_of)
                    if keys is None or refs is None:
                        continue
                    key_ids = varints(keys).tolist()
                    if not wanted.intersection(key_ids):
                        continue
                    tags = {strings[k].decode("utf-8", "replace"): strings[v].decode("utf-8", "replace")
                            for k, v in zip(key_ids, varints(vals).tolist()) if k in wanted}
                    what = kind_of(tags)
                    if not what:
                        continue
                    if not len(ordered[0]):
                        continue
                    nodes = np.cumsum(signed(varints(refs)))
                    at = np.searchsorted(ordered[0], nodes)
                    at[at >= len(ordered[0])] = 0
                    held = ordered[0][at] == nodes
                    if held.sum() < 2:
                        continue
                    ways.append((what[0], what[1], ordered[1][at[held]], ordered[2][at[held]]))
    out = Extract()
    out.ways = ways
    if ordered is None:
        return out
    # The relations with an outline near the box, and the nodes of theirs not yet held.
    live = {r: (kind, way_ids) for r, (kind, way_ids) in relations.items() if member_near.intersection(way_ids)}
    wanted_nodes = [member_refs[w] for _, way_ids in live.values() for w in way_ids if w in member_refs]
    if wanted_nodes:
        need = np.unique(np.concatenate(wanted_nodes))
        if len(ordered[0]):
            at = np.minimum(np.searchsorted(ordered[0], need), len(ordered[0]) - 1)
            need = need[ordered[0][at] != need]
        more_ids, more_lats, more_lons = [ordered[0]], [ordered[1]], [ordered[2]]
        for raw in blocks(path) if len(need) else ():
            groups, granularity, lat_offset, lon_offset = [], 100, 0, 0
            for number, _, value in fields(raw):
                if number == 2 and len(value) and value[0] >> 3 == 2:
                    groups.append(value)
                elif number == 17:
                    granularity = value
                elif number == 19:
                    lat_offset = value - (1 << 64) if value >> 63 else value
                elif number == 20:
                    lon_offset = value - (1 << 64) if value >> 63 else value
            for group in groups:
                for number, _, value in fields(group):
                    if number != 2:
                        continue
                    part = {n: v for n, _, v in fields(value) if n in (1, 8, 9)}
                    node = np.cumsum(signed(varints(part[1])))
                    if node[-1] < need[0] or node[0] > need[-1]:
                        continue
                    keep = np.isin(node, need)
                    if keep.any():
                        more_ids.append(node[keep])
                        more_lats.append((lat_offset + granularity * np.cumsum(signed(varints(part[8])))[keep]) * 1e-9)
                        more_lons.append((lon_offset + granularity * np.cumsum(signed(varints(part[9])))[keep]) * 1e-9)
        all_ids = np.concatenate(more_ids)
        order = np.argsort(all_ids, kind="stable")
        ordered = (all_ids[order], np.concatenate(more_lats)[order], np.concatenate(more_lons)[order])

    def placed(nodes):
        at = np.minimum(np.searchsorted(ordered[0], nodes), len(ordered[0]) - 1)
        held = ordered[0][at] == nodes
        return ordered[1][at[held]], ordered[2][at[held]], bool(held.all())

    for kind, way_ids in live.values():
        whole = all(w in member_refs for w in way_ids)
        closed, loose = rings_of([member_refs[w] for w in way_ids if w in member_refs])
        rings = []
        for ring in closed:
            lat, lon, every = placed(ring)
            whole = whole and every
            if every:
                rings.append((lat, lon))
            else:
                loose.append(ring)
        if rings:
            out.areas.append((kind, rings))
        if loose or not whole:
            out.partial += 1
        for chain in loose:                                      # No filling what is not closed: its shore, as a line.
            lat, lon, _ = placed(chain)
            if kind == K_WATER and len(lat) >= 2:
                out.ways.append((K_WATER_LINE, "shore", lat, lon))
    if said:
        said("%d ways to draw, %d areas from relations, %d relations only partly in the extract" % (len(out.ways), len(out.areas), out.partial))
    return out


# ---- Where things go: the whole map's pixels at a zoom, as src/manager_map.h has them.
def world(lat, lon, zoom):
    size = 256.0 * (1 << zoom)
    lat = np.radians(np.clip(lat, -FURTHEST, FURTHEST))
    return (np.asarray(lon) + 180.0) / 360.0 * size, (1 - np.arcsinh(np.tan(lat)) / math.pi) / 2 * size


def squares_of(box, zoom):
    """(first column, first row, last column, last row) of the squares the box touches."""
    x0, y0 = world(box[2], box[1], zoom)
    x1, y1 = world(box[0], box[3], zoom)
    most = (1 << zoom) - 1
    return (max(0, int(x0) // SIDE), max(0, int(y0) // SIDE), min(most, int(x1) // SIDE), min(most, int(y1) // SIDE))


def clip_ring(x, y, x0, y0, x1, y1):
    """A closed ring cut to a rectangle, one side at a time. May come back empty."""
    for side in range(4):
        if len(x) < 3:
            return x[:0], y[:0]
        if side == 0:
            inside = x >= x0
        elif side == 1:
            inside = x <= x1
        elif side == 2:
            inside = y >= y0
        else:
            inside = y <= y1
        if inside.all():
            continue
        nx, ny, next_inside = np.roll(x, -1), np.roll(y, -1), np.roll(inside, -1)
        cross = inside != next_inside
        with np.errstate(divide="ignore", invalid="ignore"):
            if side < 2:
                edge = x0 if side == 0 else x1
                cx = np.full(len(x), float(edge))
                cy = y + (ny - y) * (edge - x) / (nx - x)
            else:
                edge = y0 if side == 2 else y1
                cy = np.full(len(x), float(edge))
                cx = x + (nx - x) * (edge - y) / (ny - y)
        keep = np.column_stack([inside, cross]).ravel()
        x = np.column_stack([x, cx]).ravel()[keep]
        y = np.column_stack([y, cy]).ravel()[keep]
    return x, y


def draw_squares(extract, box, zoom, each):
    """Draws every square of `box` at `zoom` and hands each to `each(column, row, rgb)`: 256 by 256 by 3 bytes."""
    import cairo
    ways = extract.ways
    first_column, first_row, last_column, last_row = squares_of(box, zoom)
    # Each way in the squares it may touch, with its own pixels worked out once.
    buckets = {}
    scale = 2.0 ** ((zoom - 14) / 2.0)                          # Widths grow half as fast as the map does.
    reach = 8
    for kind, detail, lat, lon in ways:
        if kind == K_BUILDING and zoom < BUILDINGS_FROM:
            continue
        if kind == K_ROAD and zoom < ROAD_FROM[ROADS[detail][0]]:
            continue
        if kind in (K_GREEN, K_WATER) and zoom < 9:
            continue
        x, y = world(lat, lon, zoom)
        c0, c1 = int((x.min() - reach) // SIDE), int((x.max() + reach) // SIDE)
        r0, r1 = int((y.min() - reach) // SIDE), int((y.max() + reach) // SIDE)
        if c1 < first_column or c0 > last_column or r1 < first_row or r0 > last_row:
            continue
        if kind in (K_GREEN, K_WATER, K_BUILDING) and x.max() - x.min() < 1.5 and y.max() - y.min() < 1.5:
            continue                                             # Smaller than a pixel.
        item = (kind, detail, [(x, y)])
        for column in range(max(c0, first_column), min(c1, last_column) + 1):
            for row in range(max(r0, first_row), min(r1, last_row) + 1):
                buckets.setdefault((column, row), []).append(item)
    # Areas of several rings: cut to the box, then to each row of squares, then to each square, so that a lake's
    # whole shore is not walked again for every square it covers.
    for kind, rings in extract.areas if zoom >= 9 else ():
        cut = [clip_ring(*world(lat, lon, zoom), first_column * SIDE - reach, first_row * SIDE - reach,
                         (last_column + 1) * SIDE + reach, (last_row + 1) * SIDE + reach) for lat, lon in rings]
        cut = [(x, y) for x, y in cut if len(x) >= 3]
        if not cut:
            continue
        for row in range(first_row, last_row + 1):
            band = [clip_ring(x, y, -1e12, row * SIDE - reach, 1e12, (row + 1) * SIDE + reach) for x, y in cut]
            band = [(x, y) for x, y in band if len(x) >= 3]
            for column in range(first_column, last_column + 1) if band else ():
                part = [clip_ring(x, y, column * SIDE - reach, -1e12, (column + 1) * SIDE + reach, 1e12) for x, y in band]
                part = [(x, y) for x, y in part if len(x) >= 3]
                if part:
                    buckets.setdefault((column, row), []).append((kind, "", part))
    surface = cairo.ImageSurface(cairo.FORMAT_RGB24, SIDE, SIDE)
    made = 0
    for row in range(first_row, last_row + 1):
        for column in range(first_column, last_column + 1):
            ctx = cairo.Context(surface)
            ctx.set_source_rgb(*[v / 255 for v in GROUND])
            ctx.paint()
            ctx.translate(-column * SIDE, -row * SIDE)
            ctx.set_line_cap(cairo.LINE_CAP_ROUND)
            ctx.set_line_join(cairo.LINE_JOIN_ROUND)
            items = buckets.get((column, row), ())

            def path(x, y):
                ctx.move_to(x[0], y[0])
                for i in range(1, len(x)):
                    ctx.line_to(x[i], y[i])

            ctx.set_fill_rule(cairo.FILL_RULE_EVEN_ODD)          # An island is a ring inside a ring.
            for wanted, colour in ((K_GREEN, GREEN), (K_WATER, WATER), (K_BUILDING, BUILDING)):
                ctx.set_source_rgb(*[v / 255 for v in colour])
                for kind, _, rings in items:
                    if kind != wanted:
                        continue
                    for x, y in rings:
                        if len(x) >= 3:
                            path(x, y)
                            ctx.close_path()
                    ctx.fill()
            ctx.set_source_rgb(*[v / 255 for v in WATER])
            for kind, detail, rings in items:
                if kind == K_WATER_LINE:
                    ctx.set_line_width(max(0.6, WATER_LINES[detail] * scale))
                    path(*rings[0])
                    ctx.stroke()
            ctx.set_source_rgb(*[v / 255 for v in RAIL])
            ctx.set_line_width(max(0.6, 0.9 * scale))
            ctx.set_dash([4 * max(1.0, scale), 3 * max(1.0, scale)])
            for kind, _, rings in items:
                if kind == K_RAIL:
                    path(*rings[0])
                    ctx.stroke()
            ctx.set_dash([])
            # Roads, the least first so the greater lie over them: each class's dark edge, then its colour.
            for order in range(6, -1, -1):
                for edge in (True, False):
                    for kind, detail, rings in items:
                        if kind != K_ROAD or ROADS[detail][0] != order:
                            continue
                        x, y = rings[0]
                        _, colour, width = ROADS[detail]
                        width = max(0.7, width * scale)
                        if edge:
                            if width < 2.0:
                                continue
                            ctx.set_source_rgb(*[v / 255 for v in GROUND])
                            ctx.set_line_width(width + 1.6)
                        else:
                            ctx.set_source_rgb(*[v / 255 for v in colour])
                            ctx.set_line_width(width)
                        path(x, y)
                        ctx.stroke()
            surface.flush()
            pixels = np.frombuffer(surface.get_data(), np.uint8).reshape(SIDE, surface.get_stride())[:, :SIDE * 4].reshape(SIDE, SIDE, 4)
            each(column, row, np.ascontiguousarray(pixels[:, :, 2::-1]))      # The surface holds blue first.
            made += 1
    return made


def rgb565(rgb):
    r, g, b = rgb[:, :, 0].astype(np.uint16), rgb[:, :, 1].astype(np.uint16), rgb[:, :, 2].astype(np.uint16)
    return ((r & 0xF8) << 8 | (g & 0xFC) << 3 | b >> 3).astype("<u2").tobytes()


def png(path, rgb):
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    rows = b"".join(b"\0" + rgb[y].tobytes() for y in range(rgb.shape[0]))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", rgb.shape[1], rgb.shape[0], 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b""))


def render(extract, box, zooms, out, preview=None, said=None):
    total = 0
    for zoom in zooms:
        def each(column, row, rgb, zoom=zoom):
            folder = os.path.join(out, str(zoom), str(column))
            os.makedirs(folder, exist_ok=True)
            with open(os.path.join(folder, "%d.565" % row), "wb") as f:
                f.write(rgb565(rgb))
            if preview:
                os.makedirs(os.path.join(preview, str(zoom), str(column)), exist_ok=True)
                png(os.path.join(preview, str(zoom), str(column), "%d.png" % row), rgb)
        made = draw_squares(extract, box, zoom, each)
        total += made
        if said:
            said("zoom %d: %d squares" % (zoom, made))
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, "credit.txt"), "w") as f:
        f.write(CREDIT + "\n")
    return total


def main(argv):
    try:
        extract, out = argv[0], argv[1]
        at = argv.index("--box")
        box = tuple(float(v) for v in argv[at + 1:at + 5])
        zooms = (11, 16)
        if "--zooms" in argv:
            low, _, high = argv[argv.index("--zooms") + 1].partition("-")
            zooms = (int(low), int(high or low))
        preview = argv[argv.index("--preview") + 1] if "--preview" in argv else None
        pack = argv[argv.index("--pack") + 1] if "--pack" in argv else None
        dated = argv[argv.index("--source-date") + 1] if "--source-date" in argv else None
        if len(box) != 4 or box[0] >= box[2] or box[1] >= box[3] or not 0 <= zooms[0] <= zooms[1] <= DEEPEST or not os.path.isfile(extract):
            raise ValueError
    except (IndexError, ValueError):
        sys.exit(__doc__)
    if pack:
        import map_pack
        dated = dated or data_date(extract)
        if not dated:
            sys.exit("the extract's header does not say what day its data is from: give --source-date YYYY-MM-DD")
        if not (map_pack.plain(pack.strip(), map_pack.NAME_MOST) and map_pack.a_date(dated)):
            sys.exit("a pack's name is 1 to %d plain characters, and its date YYYY-MM-DD" % map_pack.NAME_MOST)
    count = sum((squares_of(box, z)[2] - squares_of(box, z)[0] + 1) * (squares_of(box, z)[3] - squares_of(box, z)[1] + 1) for z in range(zooms[0], zooms[1] + 1))
    print("%d squares to draw, %.0f MB" % (count, count * SIDE * SIDE * 2 / 1e6))
    read = read_extract(extract, box, said=print)
    total = render(read, box, range(zooms[0], zooms[1] + 1), out, preview, said=print)
    print("%d squares written" % total)
    if pack:
        made, wrong = map_pack.make(out, pack, dated, box, STYLE, CREDIT)
        print("pack %s: %d squares, data of %s" % (made["name"], made["squares"], dated))
        for line in wrong:
            print("  wrong: %s" % line)
        if not map_pack.folder_named(os.path.basename(os.path.abspath(out))):
            print("put it on the card as maps/%s" % map_pack.folder_for(made["name"]))
        return 1 if wrong else 0
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
