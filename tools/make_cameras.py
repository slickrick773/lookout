#!/usr/bin/env python3
"""Plate readers, and police and city cameras, that volunteers have put on OpenStreetMap, in one small file for the map on both handhelds, the 3.5" and the 4.3".

    make_cameras.py "AREA" EXTRACT.osm.pbf [EXTRACT ...] [--spots LIST.csv] [--card CARD] [--out FOLDER]

AREA is what the extracts cover, in your words, up to 39 plain characters. Each EXTRACT is an
OpenStreetMap extract in its PBF form, as regional download sites give it. The file is written as
FOLDER/cameras.cam, or in this folder. With --card, the card's own folder as the computer shows it,
it is also copied there as maps/cameras.cam and read back from the card, byte for byte. One already
there is replaced only once the new one is whole beside it. Nothing is fetched, and only counts are
printed, never a place.

Taken: each node that is man_made=surveillance with ALPR in its surveillance:type, once by its
number though two extracts share a border, as the newer extract has it. Its directions are from
"direction", else "camera:direction". One mapped as a way is left out, and how many is said.
Taken too, as police cameras: each such node that is a camera and no plate reader, and whose operator
has the word police in its name. And, as city cameras, those a town, a city, a village or a county runs
itself: its operator is "City of ...", "Town of ..." or the like, or has such a word in its name and
operator:type is government. Not a road or transport department's, a school's, or a college's that has a
city's name, not one mapped as watching traffic, and not one whose operator:type is private. Both have
the same kind in the file and the same mark on the board; how many of each is said here.

--spots adds places where some list says a camera was bought, and nobody has confirmed one. The board
marks them with a question mark. LIST.csv is plain: a line for each, latitude and then longitude in
degrees, and whatever follows is not read; a first line of words, with no digit in it, is passed by
as a heading, and any other line that is not a place stops it and is named. One within 40 m of a
camera in the file, or of a spot already taken, is left out.

The file, all numbers little-endian:

    512 bytes            text, key=value lines, filled out with new lines:
                             lookout-cameras=1      the format; a board refuses a number it does not know
                             source-date=2026-12-20 the day the data is from, the oldest extract's
                             area=                  AREA
                             credit=(C) ...         the line the page must show
                             cells=                 how many entries the index has
                             cameras=               how many records
                             other-cells=           only where there is a second part, below: its
                             police=                entries, its police and city cameras and its spots that
                             unconfirmed=           nobody has confirmed
    12 bytes a square    key, first record, how many records (4 bytes each), by key. The key is
                         row * 4096 + column of the web-map square at zoom 12, and only squares with a
                         camera are there. Filled with zeros to a whole number of 512 bytes
    16 bytes a camera    x and y, 4 bytes each, its shares of the whole map as src/manager_map.h's
                         share() has them; its kind (1 a plate reader, 2 a police or city camera, 3 a spot not
                         confirmed; a reader skips one it does not know); how many directions, up to 5; five bearings, degrees clockwise from
                         north halved, 255 where there is none; a zero. In the index's order, and in a
                         square by y, then x, then kind
    the second part      only where there is something for it: zeros to a whole number of 512 bytes, and then
                         an index and records of the same form, of the police and city cameras and the spots.
                         The first part holds plate readers alone, so a board from before this reads
                         the file as it always did, and knows nothing of the rest

It needs numpy, as tools/render_squares.py does, which reads the extracts. OpenStreetMap's data is
under the Open Database Licence, and so is this file.
"""
import csv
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
PLATE_READER, POLICE, UNCONFIRMED = 1, 2, 3
CITY = 4                                                      # Here alone, to be counted apart: in the file it is a POLICE one.
NEAR_M = 40                                                   # A spot this near a camera is that camera.
SPOTS_MOST = 5000
AREA_MOST = 39
DIRECTIONS_MOST = 5
WRONG_CALL = ("That line is not as this needs it: a name of up to %d plain characters in quotation marks, a space, and then the state's file.\n"
              "Look at the spaces and the quotation marks, and type it again. With nothing after its own name this says all it can do." % AREA_MOST)
NO_BEARING = 255
KEYS = ("lookout-cameras", "source-date", "area", "credit", "cells", "cameras")
OTHER_KEYS = ("other-cells", "police", "unconfirmed")
COMPASS = {word: i * 22.5 for i, word in enumerate("N NNE NE ENE E ESE SE SSE S SSW SW WSW W WNW NW NNW".split())}
NUMBER = r"[+-]?[0-9]{1,3}(?:\.[0-9]{1,9})?"
# Who runs a camera, by its name: "City of ..."; a name with such a word in it; and what makes it another body, or a wider one.
PLACE_OF = re.compile(r"(?:the )?(?:city(?: and county)?|town(?:ship)?|village|borough|county) of \w", re.I)
PLACE = re.compile(r"\b(?:city|town(?:ship)?|village|borough|county)\b", re.I)
NOT_ITSELF = re.compile(r"\b(?:transport\w*|traffic|highways?|roads? (?:commission|department|dept|division)|d\.?o\.?t|toll(?:s|(?:way|road|bridge|booth|gate|plaza)s?)?|schools?|hospital|medical cent(?:er|re)|homeowners?|association"
                        r"|apartments?|condominiums?|chamber|llc|inc|ltd)\b", re.I)
# Asked only of a name that is not "City of ..." itself: a town may be named for its college.
WIDER = re.compile(r"\b(?:state|federal|national|united states|universit\w*|colleges?)\b", re.I)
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


def police_camera(tags):
    """A camera that says a police department runs it: not a guard's post or a gunshot sensor, which have the same key."""
    kinds = [t.strip().upper() for t in tags.get("surveillance:type", "camera").split(";")]
    return tags.get("man_made") == "surveillance" and "CAMERA" in kinds and "ALPR" not in kinds and bool(re.search(r"\bpolice\b", tags.get("operator", ""), re.I))


def city_camera(tags):
    """A camera that says a town, a city, a village or a county itself runs it."""
    kinds = [t.strip().upper() for t in tags.get("surveillance:type", "camera").split(";")]
    if tags.get("man_made") != "surveillance" or "CAMERA" not in kinds or "ALPR" in kinds:
        return False
    if any(t.strip().lower() == "traffic" for key in ("surveillance", "surveillance:zone") for t in tags.get(key, "").split(";")):
        return False                                          # It watches the flow of traffic.
    operator, sort = tags.get("operator", "").strip(), tags.get("operator:type", "").strip().lower()
    if sort not in ("", "government", "public") or NOT_ITSELF.search(operator):
        return False
    return bool(PLACE_OF.match(operator)) or (sort == "government" and bool(PLACE.search(operator)) and not WIDER.search(operator))


def kind_of(tags):
    return PLATE_READER if plate_reader(tags) else POLICE if police_camera(tags) else CITY if city_camera(tags) else 0


# ---- The extract.
def cameras_in(path):
    """({node: (north, east, bearings, kind)}, ways left out) of one extract."""
    found, ways = {}, 0
    for raw in osm.blocks(path):
        if b"surveillance" not in raw:                        # Most blocks: not worth taking apart.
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
            kind = kind_of(tags)
            if kind:
                found[int(node)] = ((lat_offset + granularity * int(lat)) * 1e-9, (lon_offset + granularity * int(lon)) * 1e-9, bearings(tags), kind)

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
                    ways += bool(kind_of(tags_of({n: v for n, _, v in osm.fields(value) if n in (2, 3)})))
    return found, ways


# ---- Spots nobody has confirmed.
def metres(one, other):
    """Between two places near each other, by the plain rule for so short a way."""
    east = (one[1] - other[1] + 180) % 360 - 180
    return math.hypot((one[0] - other[0]) * 111320, east * 111320 * math.cos(math.radians(one[0])))


class Near:
    """Whether a place is within NEAR_M of any put in, without asking them all: by squares of a thousandth of a degree north,
    and as many metres east."""
    def __init__(self):
        self.squares = {}

    @staticmethod
    def row(north):
        return math.floor(north * 1000)

    @staticmethod
    def column(row, east):
        return math.floor(east * 1000 * max(0.01, math.cos(math.radians(row / 1000))))

    def add(self, place):
        row = self.row(place[0])
        self.squares.setdefault((row, self.column(row, place[1])), []).append(place)

    def has(self, place):
        for row in range(self.row(place[0]) - 1, self.row(place[0]) + 2):
            column = self.column(row, place[1])
            for c in range(column - 1, column + 2):
                if any(metres(place, p) <= NEAR_M for p in self.squares.get((row, c), ())):
                    return True
        return False


def spots_in(path):
    """[(north, east)] of a plain list. ValueError names the line that is not two numbers, never what is on it."""
    spots = []
    with open(path, newline="", encoding="utf-8-sig", errors="replace") as f:
        try:
            for i, line in enumerate(f):
                row = next(csv.reader([line]), [])            # A line by itself: a quotation mark never closed would take the lines after it into its note.
                if not any(part.strip() for part in row):
                    continue
                try:
                    north, east = float(row[0]), float(row[1])
                except (ValueError, IndexError):
                    if i:
                        raise ValueError("line %d of the list is not a latitude, a comma and a longitude" % (i + 1)) from None
                    if any(c.isdigit() for c in line):        # Words alone are what its columns are called. With a number in it, it may be a place.
                        raise ValueError("line 1 of the list has a number in it but is not a latitude, a comma and a longitude. "
                                         "If it is a heading, take it out") from None
                    continue
                if not (abs(north) <= osm.FURTHEST and abs(east) <= 180):
                    raise ValueError("line %d of the list is not a place on the map" % (i + 1))
                spots.append((north, east))
        except csv.Error:
            raise ValueError("the list is not plain text") from None
    if not spots or len(spots) > SPOTS_MOST:
        raise ValueError("the list has %s" % ("more than %d places in it" % SPOTS_MOST if spots else "no place in it"))
    return spots


def unconfirmed(spots, cameras):
    """Those of the spots that are at no camera, each once."""
    there, left = Near(), []
    for camera in cameras:
        there.add(camera)
    for spot in spots:
        if not there.has(spot):
            there.add(spot)
            left.append(spot + ((), UNCONFIRMED))
    return left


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


def part_of(cameras):
    """An index and its records, of (north, east, bearings, kind) each: (squares, bytes)."""
    rows = []
    for north, east, looks, kind in cameras:
        x, y = share(north, east)
        rows.append((key_of(x, y), y, x, kind, tuple(looks)))
    rows.sort()
    cells = {}
    for row in rows:
        cells[row[0]] = cells.get(row[0], 0) + 1
    index, first = b"", 0
    for key, count in cells.items():
        index += ENTRY.pack(key, first, count)
        first += count
    return len(cells), (index.ljust(filled(len(index)), b"\0")
                        + b"".join(RECORD.pack(x, y, kind, len(looks), bytes(looks).ljust(DIRECTIONS_MOST, bytes([NO_BEARING])), 0) for _, y, x, kind, looks in rows))


def file_of(area, dated, cameras):
    """The whole file, of (north, east, bearings, kind) each. With plate readers alone it is what it was before there were others."""
    readers = [c for c in cameras if c[3] == PLATE_READER]
    others = [c for c in cameras if c[3] != PLATE_READER]
    cells, part = part_of(readers)
    said = list(zip(KEYS, (FORMAT, dated, area, osm.CREDIT, cells, len(readers))))
    if others:
        cells, second = part_of(others)
        part = part.ljust(filled(len(part)), b"\0") + second
        said += zip(OTHER_KEYS, (cells, sum(1 for c in others if c[3] == POLICE), sum(1 for c in others if c[3] == UNCONFIRMED)))
    return "".join("%s=%s\n" % pair for pair in said).encode("ascii").ljust(BLOCK, b"\n") + part


def check(data):
    """Holds a file against its form. Returns its head, as {key: value}; ValueError says what is wrong."""
    def must(so, what):
        if not so:
            raise ValueError("not as the file should be: %s" % what)

    def part(at, cells, cameras, kinds):
        """One index and its records, from `at` on: where it ends, and how many there are of each kind."""
        start = at + filled(cells * ENTRY.size)
        must(len(data) >= start + cameras * RECORD.size, "its length")
        must(not any(data[at + cells * ENTRY.size:start]), "what fills out the index")
        before, had, many = -1, 0, dict.fromkeys(kinds, 0)
        for key, first, count in ENTRY.iter_unpack(data[at:at + cells * ENTRY.size]):
            must(key > before and first == had and 0 < count <= cameras - had, "the index")
            before, last = key, (-1, -1, -1)
            for x, y, kind, looks, ways, zero in RECORD.iter_unpack(data[start + had * RECORD.size:start + (had + count) * RECORD.size]):
                must(kind in kinds, "a camera's kind")
                must(key_of(x, y) == key and (y, x, kind) >= last, "a camera's square or order")
                must(looks <= DIRECTIONS_MOST and zero == 0 and all(b < 180 for b in ways[:looks])
                     and all(b == NO_BEARING for b in ways[looks:]), "a camera's directions")
                last = (y, x, kind)
                many[kind] += 1
            had += count
        must(had == cameras, "the index leaves cameras out")
        return start + cameras * RECORD.size, many

    must(len(data) >= BLOCK, "cut short")
    lines = data[:BLOCK].decode("ascii", "replace").rstrip("\n").split("\n")
    must(lines[0] == "lookout-cameras=%d" % FORMAT, "its first line")
    head = dict(line.partition("=")[::2] for line in lines)
    must(tuple(head) in (KEYS, KEYS + OTHER_KEYS) and len(lines) == len(head), "its lines")
    must(map_pack.a_date(head["source-date"]), "its date")
    must(map_pack.plain(head["area"], AREA_MOST) and map_pack.plain(head["credit"], map_pack.CREDIT_MOST), "its area or credit")
    must(all(head[key].isdigit() for key in ("cells", "cameras") + OTHER_KEYS if key in head), "its counts")
    end, _ = part(BLOCK, int(head["cells"]), int(head["cameras"]), (PLATE_READER,))
    if "police" in head:
        begins = filled(end)
        must(len(data) >= begins and not any(data[end:begins]), "what fills out its first part")
        police, spots = int(head["police"]), int(head["unconfirmed"])
        end, many = part(begins, int(head["other-cells"]), police + spots, (POLICE, UNCONFIRMED))
        must(many == {POLICE: police, UNCONFIRMED: spots} and police + spots > 0, "its counts")
    must(len(data) == end, "its length")
    return head


def marks(data):
    """(x, y, kind) of every mark in a file, of both its parts. ValueError if it is not one."""
    head, at = check(data), BLOCK
    for cells, cameras in ((int(head["cells"]), int(head["cameras"])), (int(head.get("other-cells", 0)), int(head.get("police", 0)) + int(head.get("unconfirmed", 0)))):
        at += filled(cells * ENTRY.size)
        end = at + cameras * RECORD.size
        for x, y, kind, *_ in RECORD.iter_unpack(data[at:end]):
            yield x, y, kind
        at = filled(end)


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
    given, argv = argv, list(argv)
    try:
        card, out, listed = make_map.option(argv, "--card"), make_map.option(argv, "--out"), make_map.option(argv, "--spots")
        area, extracts = argv[0].strip(), argv[1:]
        if not extracts or any(a.startswith("--") for a in argv) or not map_pack.plain(area, AREA_MOST):
            raise ValueError
    except (IndexError, ValueError):                          # Somebody whose space or quotation mark is missing needs that word, not all of the above.
        sys.exit(WRONG_CALL if given else __doc__)
    began = time.time()
    try:
        if card and not os.path.isdir(card[0]):               # Said now, not after the reading.
            raise ValueError("no card at %s" % card[0])
        spots = spots_in(listed[0]) if listed else []
        dates = [osm.data_date(path) for path in extracts]
        if None in dates:
            raise ValueError("extract %d does not say what day its data is from" % (dates.index(None) + 1))
        cameras = {}
        for dated, at in sorted(((d, i) for i, d in enumerate(dates)), reverse=True):    # The newest first: its word is kept.
            found, ways = cameras_in(extracts[at])
            print("extract %d, data of %s: %d plate readers, %d police cameras and %d city cameras, and %d mapped as ways, left out"
                  % ((at + 1, dated) + tuple(sum(1 for c in found.values() if c[3] == kind) for kind in (PLATE_READER, POLICE, CITY)) + (ways,)))
            for node, camera in found.items():
                cameras.setdefault(node, camera)
        if not cameras:
            raise ValueError("no plate reader, police camera or city camera is mapped in what was given")
        cities = sum(1 for c in cameras.values() if c[3] == CITY)
        cameras = [c[:3] + (POLICE,) if c[3] == CITY else c for c in cameras.values()]
        if spots:
            left = unconfirmed(spots, cameras)
            print("the list: %d spots, %d of them at a camera or at another spot, left out" % (len(spots), len(spots) - len(left)))
            cameras += left
        data = file_of(area, min(dates), cameras)
        folder = out[0] if out else "."
        os.makedirs(folder, exist_ok=True)
        path = os.path.join(folder, NAME)
        write(path, data)
        readers = [c for c in cameras if c[3] == PLATE_READER]
        head = check(data)
        print("%s: %d plate readers, %d with a direction, in %d squares, %d police cameras, %d city cameras, %d spots not confirmed, %d bytes, data of %s, read back whole"
              % (path, len(readers), sum(1 for c in readers if c[2]), int(head["cells"]), int(head.get("police", 0)) - cities, cities, int(head.get("unconfirmed", 0)), len(data), min(dates)))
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
