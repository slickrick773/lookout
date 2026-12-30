#!/usr/bin/env python3
"""Plate readers that volunteers have put on OpenStreetMap, in one small file for the map on the handheld and the 4.3" board.

    make_cameras.py "AREA" EXTRACT.osm.pbf [EXTRACT ...] [--card CARD] [--out FOLDER]

AREA is what the extracts cover, in your words, up to 39 plain characters. Each EXTRACT is an
OpenStreetMap extract in its PBF form, as regional download sites give it. The file is written as
FOLDER/cameras.cam, or in this folder. With --card, the card's own folder as the computer shows it,
it is also copied there as maps/cameras.cam and read back from the card, byte for byte. One already
there is replaced only once the new one is whole beside it. Nothing is fetched, and only counts are
printed, never a place.

Taken: each node that is man_made=surveillance with ALPR in its surveillance:type, once by its
number though two extracts share a border, as the newer extract has it. Its directions are from
"direction", else "camera:direction". One mapped as a way is left out, and how many is said.

The file, all numbers little-endian:

    512 bytes            text, key=value lines, filled out with new lines:
                             lookout-cameras=1      the format; a board refuses a number it does not know
                             source-date=2026-12-20 the day the data is from, the oldest extract's
                             area=                  AREA
                             credit=(C) ...         the line the page must show
                             cells=                 how many entries the index has
                             cameras=               how many records
    12 bytes a square    key, first record, how many records (4 bytes each), by key. The key is
                         row * 4096 + column of the web-map square at zoom 12, and only squares with a
                         camera are there. Filled with zeros to a whole number of 512 bytes
    16 bytes a camera    x and y, 4 bytes each, its shares of the whole map as src/manager_map.h's
                         share() has them; its kind (1 a plate reader; a reader skips one it does not
                         know); how many directions, up to 5; five bearings, degrees clockwise from
                         north halved, 255 where there is none; a zero. In the index's order, and in a
                         square by y, then x, then kind

It needs numpy, as tools/render_squares.py does, which reads the extracts. OpenStreetMap's data is
under the Open Database Licence, and so is this file.
"""
import math
import os
import re
import shutil
import struct
import sys
import time
import zlib

import make_map
import map_pack
import render_squares as osm

FORMAT = 1
NAME = "cameras.cam"
BLOCK = 512
ZOOM = 12                                                     # The index's squares.
ENTRY = struct.Struct("<III")
RECORD = struct.Struct("<IIBB5sB")
PLATE_READER = 1
AREA_MOST = 39
DIRECTIONS_MOST = 5
NO_BEARING = 255
KEYS = ("lookout-cameras", "source-date", "area", "credit", "cells", "cameras")
COMPASS = {word: i * 22.5 for i, word in enumerate("N NNE NE ENE E ESE SE SSE S SSW SW WSW W WNW NW NNW".split())}
NUMBER = r"[+-]?[0-9]{1,3}(?:\.[0-9]{1,9})?"
RANGE = re.compile(r"(%s|[A-Z]{1,3})\s*-\s*(%s|[A-Z]{1,3})" % (NUMBER, NUMBER))


# ---- Which way a camera looks.
def angle(text):
    """Degrees of a number or a compass word, or None. More than a turn too many is a slip of the keys, not a direction."""
    if text in COMPASS:
        return COMPASS[text]
    if not re.fullmatch(NUMBER, text) or abs(float(text)) >= 720:
        return None
    return float(text) % 360


def bearing(text):
    """One direction as the file holds it, or None: a number, a compass word, or the middle of a range."""
    text = text.strip().upper()
    at = angle(text)
    between = RANGE.fullmatch(text) if at is None else None
    if between:
        one, other = angle(between[1]), angle(between[2])
        if one is None or other is None:
            return None
        turn = (other - one) % 360
        if turn > 350 or (not turn and between[1] != between[2]):
            return None                                       # 0-360 is all the way round: no direction at all.
        at = one + (turn if turn <= 180 else turn - 360) / 2   # No lens sees more than half way round: written the other way about.
    return None if at is None else int(at % 360 / 2) % 180


def bearings(tags):
    """Up to five directions, in the order given, none twice."""
    for key in ("direction", "camera:direction"):
        found = []
        for part in re.split("[;,]", tags.get(key, "")):
            one = bearing(part)
            if one is not None and one not in found:
                found.append(one)
        if found:
            return tuple(found[:DIRECTIONS_MOST])
    return ()


def plate_reader(tags):
    return tags.get("man_made") == "surveillance" and "ALPR" in (t.strip().upper() for t in tags.get("surveillance:type", "").split(";"))


# ---- The extract.
def cameras_in(path):
    """({node: (north, east, bearings)}, ways left out) of one extract."""
    found, ways = {}, 0
    for raw in osm.blocks(path):
        if b"alpr" not in raw.lower():                        # Most blocks: not worth taking apart.
            continue
        strings, groups, granularity, lat_offset, lon_offset = [], [], 100, 0, 0
        for number, _, value in osm.fields(raw):
            if number == 1:
                strings = [bytes(v).decode("utf-8", "replace") for n, _, v in osm.fields(value) if n == 1]
            elif number == 2:
                groups.append(value)
            elif number == 17:
                granularity = value
            elif number == 19:
                lat_offset = value - (1 << 64) if value >> 63 else value
            elif number == 20:
                lon_offset = value - (1 << 64) if value >> 63 else value

        def keep(node, lat, lon, tags):
            if plate_reader(tags):
                found[int(node)] = ((lat_offset + granularity * int(lat)) * 1e-9, (lon_offset + granularity * int(lon)) * 1e-9, bearings(tags))

        def tags_of(part):
            return {strings[k]: strings[v] for k, v in zip(osm.varints(part.get(2, b"")).tolist(), osm.varints(part.get(3, b"")).tolist())}

        for group in groups:
            for number, _, value in osm.fields(group):
                if number == 2:                               # Dense nodes: every node's tags in one row, a 0 after each node's.
                    part = {n: v for n, _, v in osm.fields(value) if n in (1, 8, 9, 10)}
                    if not part.get(10):
                        continue
                    node, lat, lon = (osm.np.cumsum(osm.signed(osm.varints(part[n]))) for n in (1, 8, 9))
                    at, tags, row = 0, {}, iter(osm.varints(part[10]).tolist())
                    for key in row:
                        if key:
                            tags[strings[key]] = strings[next(row)]
                            continue
                        if tags:
                            keep(node[at], lat[at], lon[at], tags)
                            tags = {}
                        at += 1
                elif number == 1:                             # A node by itself.
                    part = {n: v for n, _, v in osm.fields(value)}
                    keep(*(osm.signed(osm.np.array([part[n]], osm.np.uint64))[0] for n in (1, 8, 9)), tags_of(part))
                elif number == 3:
                    ways += plate_reader(tags_of({n: v for n, _, v in osm.fields(value) if n in (2, 3)}))
    return found, ways


# ---- The file.
def share(north, east):
    """A place as two 32-bit shares of the whole map: squares::share() of src/manager_map.h, step for step."""
    latitude = max(-osm.FURTHEST, min(osm.FURTHEST, north)) * math.pi / 180
    x, y = (east + 180) / 360 * 256, (1 - math.asinh(math.tan(latitude)) / math.pi) / 2 * 256
    return tuple(max(0, min(0xFFFFFFFF, int(part / 256 * 4294967296.0))) for part in (x, y))


def key_of(x, y):
    return (y >> 32 - ZOOM) * (1 << ZOOM) + (x >> 32 - ZOOM)


def filled(count):
    return -(-count // BLOCK) * BLOCK


def file_of(area, dated, cameras):
    """The whole file, of (north, east, bearings) each."""
    rows = []
    for north, east, looks in cameras:
        x, y = share(north, east)
        rows.append((key_of(x, y), y, x, PLATE_READER, tuple(looks)))
    rows.sort()
    cells = {}
    for row in rows:
        cells[row[0]] = cells.get(row[0], 0) + 1
    index, first = b"", 0
    for key, count in cells.items():
        index += ENTRY.pack(key, first, count)
        first += count
    text = "".join("%s=%s\n" % pair for pair in zip(KEYS, (FORMAT, dated, area, osm.CREDIT, len(cells), len(rows)))).encode("ascii")
    return (text.ljust(BLOCK, b"\n") + index.ljust(filled(len(index)), b"\0")
            + b"".join(RECORD.pack(x, y, kind, len(looks), bytes(looks).ljust(DIRECTIONS_MOST, bytes([NO_BEARING])), 0) for _, y, x, kind, looks in rows))


def check(data):
    """Holds a file against its form. Returns its head, as {key: value}; ValueError says what is wrong."""
    def must(so, what):
        if not so:
            raise ValueError("not as the file should be: %s" % what)

    must(len(data) >= BLOCK, "cut short")
    lines = data[:BLOCK].decode("ascii", "replace").rstrip("\n").split("\n")
    must(lines[0] == "lookout-cameras=%d" % FORMAT, "its first line")
    head = dict(line.partition("=")[::2] for line in lines)
    must(tuple(head) == KEYS and len(lines) == len(KEYS), "its lines")
    must(map_pack.a_date(head["source-date"]), "its date")
    must(map_pack.plain(head["area"], AREA_MOST) and map_pack.plain(head["credit"], map_pack.CREDIT_MOST), "its area or credit")
    must(head["cells"].isdigit() and head["cameras"].isdigit(), "its counts")
    cells, cameras = int(head["cells"]), int(head["cameras"])
    start = BLOCK + filled(cells * ENTRY.size)
    must(len(data) == start + cameras * RECORD.size, "its length")
    must(not any(data[BLOCK + cells * ENTRY.size:start]), "what fills out the index")
    before, at = -1, 0
    for key, first, count in ENTRY.iter_unpack(data[BLOCK:BLOCK + cells * ENTRY.size]):
        must(key > before and first == at and 0 < count <= cameras - at, "the index")
        before, last = key, (-1, -1, -1)
        for x, y, kind, looks, ways, zero in RECORD.iter_unpack(data[start + at * RECORD.size:start + (at + count) * RECORD.size]):
            must(key_of(x, y) == key and (y, x, kind) >= last, "a camera's square or order")
            must(looks <= DIRECTIONS_MOST and zero == 0 and all(b < 180 for b in ways[:looks])
                 and all(b == NO_BEARING for b in ways[looks:]), "a camera's directions")
            last = (y, x, kind)
        at += count
    must(at == cameras, "the index leaves cameras out")
    return head


def write(target, data):
    """Writes the file beside `target`, reads it back, and only then gives it its name."""
    beside = target + ".part"
    try:
        with open(beside, "wb") as f:
            f.write(data)
        with open(beside, "rb") as f:
            back = f.read()
        if back != data:
            raise ValueError("the file did not read back as it was written")
        check(back)
        os.replace(beside, target)
    finally:
        if os.path.exists(beside):
            os.remove(beside)


def to_card(path, card):
    """Copies the file to the card's maps folder and reads it back. It is not a map, so the card may be full of those."""
    target = os.path.join(card, "maps", NAME)
    if shutil.disk_usage(card).free < os.path.getsize(path) + make_map.CHUNK:
        raise ValueError("the card has no room for it")
    os.makedirs(os.path.dirname(target), exist_ok=True)
    return make_map.copied(path, target)


def main(argv):
    argv = list(argv)
    try:
        card, out = make_map.option(argv, "--card"), make_map.option(argv, "--out")
        area, extracts = argv[0].strip(), argv[1:]
        if not extracts or any(a.startswith("--") for a in argv) or not map_pack.plain(area, AREA_MOST):
            raise ValueError
    except (IndexError, ValueError):
        sys.exit(__doc__)
    began = time.time()
    try:
        if card and not os.path.isdir(card[0]):               # Said now, not after the reading.
            raise ValueError("no card at %s" % card[0])
        dates = [osm.data_date(path) for path in extracts]
        if None in dates:
            raise ValueError("extract %d does not say what day its data is from" % (dates.index(None) + 1))
        cameras = {}
        for dated, at in sorted(((d, i) for i, d in enumerate(dates)), reverse=True):    # The newest first: its word is kept.
            found, ways = cameras_in(extracts[at])
            print("extract %d, data of %s: %d plate readers, and %d mapped as ways, left out" % (at + 1, dated, len(found), ways))
            for node, camera in found.items():
                cameras.setdefault(node, camera)
        if not cameras:
            raise ValueError("no plate reader is mapped in what was given")
        data = file_of(area, min(dates), cameras.values())
        folder = out[0] if out else "."
        os.makedirs(folder, exist_ok=True)
        path = os.path.join(folder, NAME)
        write(path, data)
        print("%s: %d plate readers, %d with a direction, in %d squares, %d bytes, data of %s, read back whole"
              % (path, len(cameras), sum(1 for c in cameras.values() if c[2]), int(check(data)["cells"]), len(data), min(dates)))
        if card:
            print("on the card, and the same read back: %s" % to_card(path, card[0]))
            print("eject the card, put it in the board, and restart the board")
    except (ValueError, OSError) as error:
        print("not made: %s" % error)
        return 1
    except (zlib.error, struct.error, IndexError, KeyError, StopIteration, RuntimeError, OverflowError, MemoryError):
        print("not made: an extract is cut short, or is not one: download it again")
        return 1
    print("%d seconds" % (time.time() - began))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
