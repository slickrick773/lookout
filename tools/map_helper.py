#!/usr/bin/env python3
"""A map and its camera marks on a card, for somebody who has never used a terminal.

    python3 tools/map_helper.py

It asks which state file, which town, which card, and for a list of your own if you have one. It says
what it is about to do, and does it on a yes. The state file is an OpenStreetMap extract, .osm.pbf,
that you downloaded: nothing is fetched.
Every question can be answered beforehand:

    --file FILE         the state file, or its number in the list
    --town NAME         the town, by its name in the file
    --which NUMBER      which one, where several have that name
    --around CHOICE     town (the town), ten (about ten miles round it too) or middle (ten miles each
                        way from its middle, for a town too big to draw whole)
    --card CARD         the card's folder, its number in the list, or none
    --cameras CHOICE    replace or keep, where the card has another state's camera file
    --spots LIST        your own list of places, as tools/make_cameras.py takes it, or none
    --name NAME         the map's name, if not the town's: up to 24 plain characters
    --out FOLDER        where the finished files are kept on the computer: lookout-maps, if not given
    --yes               start without asking

The town is found in the file itself: its border's reach where the file has one, and otherwise the
place's own mark and a reach for its kind. tools/make_map.py and tools/make_cameras.py do the rest.
Both files are finished on the computer first. Nothing on the card is removed or formatted: a map of
the same name, and cameras.cam, are replaced once the new one is whole beside it.
"""
import argparse
import bisect
import difflib
import errno
import getpass
import importlib
import io
import math
import os
import re
import shlex
import shutil
import signal
import struct
import subprocess
import sys
import time
import unicodedata
import zlib
from contextlib import redirect_stdout

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PYTHON = (3, 9)
ZOOMS = (11, 16)
SQUARES_MOST = 50000                                          # Some 6.6 GB of drawing. The widest map made so far had 10,187.
CARD_A_SQUARE = 6000                                          # Bytes. That map took 5,000 a square.
SECONDS_A_MB, SECONDS_A_SQUARE = 0.35, 0.01                   # One fast Mac's; a slower computer may take three times as long.
MILE = 1 / 69.05                                              # In degrees north.
EDGE = 0.5                                                    # Miles left round what was picked.
ROUND = 10
CELL = 0.02                                                   # Degrees, some 1.4 miles: country with roads has a point of theirs in each.
BARE = 0.02                                                   # The share of a map with nothing under it that is worth a stronger word.
# How far a place reaches from its mark, in miles, where the file has no border for it.
REACH = {"city": 8, "municipality": 5, "borough": 4, "town": 4, "suburb": 2, "village": 2, "quarter": 1.5, "neighbourhood": 1, "hamlet": 1}
INSIDE = ("borough", "suburb", "quarter", "neighbourhood")    # Parts of a town: their borders are of level 9 and up, a town's own is below that.
WORK = "lookout-drawing-"                                     # And this program's number: where it draws, in the folder for the finished files.
OURS = "made-by-map-helper"                                   # An empty file in that folder: without it no folder is ever cleared away.
FAT = ("msdos", "vfat")
NOT_FAT = ("exfat", "ntfs", "ntfs3", "fuseblk")               # What a card may come as, and no board reads.
BROKEN = (zlib.error, struct.error, IndexError, KeyError, StopIteration, OverflowError, TypeError, ValueError)


class Stop(Exception):
    """The end of it, in one plain sentence."""


class Again(Exception):
    """An answer that will not do, and why."""


# ---- What it needs.
def needs():
    if sys.platform.startswith(("win", "cygwin", "msys")):
        raise Stop("The map tools do not run on Windows. Use a Mac, or a computer with Ubuntu.")
    if sys.version_info < PYTHON:
        raise Stop("This needs Python %d.%d or newer, and this is Python %d.%d. Get a newer one from https://www.python.org/downloads/ and run it again."
                   % (PYTHON + tuple(sys.version_info[:2])))
    missing = []
    for name in ("numpy", "cairo"):
        try:
            importlib.import_module(name)
        except ImportError:
            missing.append("pycairo" if name == "cairo" else name)
    if missing:
        raise Stop(to_paste(missing))
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    global make_cameras, make_map, map_pack, osm
    import make_cameras
    import make_map
    import map_pack
    import render_squares as osm


def to_paste(missing):
    here = "cd %s" % shlex.quote(ROOT)
    start = [". build/map-tools/bin/activate"]
    if not os.path.isfile(os.path.join(ROOT, "build", "map-tools", "bin", "activate")) or sys.prefix == os.path.join(ROOT, "build", "map-tools"):
        if sys.platform == "darwin":
            start = ["brew install cairo pkg-config"]
        else:
            start = ["sudo apt install python3-venv python3-dev gcc libcairo2-dev pkg-config"]
        start += ["python3 -m venv build/map-tools", ". build/map-tools/bin/activate", "python3 -m pip install numpy pycairo"]
    lines = "\n".join("    " + line for line in [here] + start + ["python3 tools/map_helper.py"])
    text = "Something this needs is not here yet: %s. Paste these lines into this window, one at a time:\n\n%s\n" % (" and ".join(missing), lines)
    if start[0].startswith("brew"):
        text += "\nIf it says brew is not found, set up Homebrew first: https://brew.sh"
    elif start[0].startswith("sudo"):
        text += "\nThose are Ubuntu's. Another Linux has the same things under its own names."
    return text


# ---- Asking.
def asked(given, question, judge):
    """The answer `judge` takes: the option's, or else what is typed, asked again until it will do."""
    while True:
        try:
            return judge(given if given is not None else input(question).strip())
        except Again as why:
            if given is not None:
                raise Stop(str(why))
            print("\n%s\n" % why)


def yes_or_no(text):
    if text.lower() in ("y", "yes"):
        return True
    if text.lower() in ("n", "no"):
        return False
    raise Again("Type yes or no.")


def numbered(text, items):
    """The item of that number, counted from 1, or None."""
    return items[int(text) - 1] if re.fullmatch("[0-9]{1,4}", text) and 1 <= int(text) <= len(items) else None


def shown(text):
    """A name from the file or a card, with nothing in it that a terminal would obey."""
    return "".join(c if c.isprintable() else "?" for c in text)


def progress(text, share=None):
    if sys.stdout.isatty():
        print("\r%s%s" % (text, "" if share is None else " %d%%" % (share * 100)), end="\n" if share is None or share >= 1 else "")
        sys.stdout.flush()
    elif not share:
        print(text)


def size_of(count):
    return "%.1f GB" % (count / 1e9) if count >= 1e9 else "%d MB" % round(count / 1e6) if count >= 1e6 else "under 1 MB" if count else "0 MB"


# ---- The state file.
def typed_path(text):
    """A path as it is typed, or as a terminal writes one dragged into it."""
    tries = [text, text.strip().strip("'\""), re.sub(r"\\(.)", r"\1", text.strip())]
    try:
        tries += shlex.split(text)[:1]
    except ValueError:
        pass
    tries = [os.path.expanduser(t) for t in tries]
    return next((t for t in tries if t and os.path.exists(t)), tries[1])


def state_files():
    """([state files, the newest first], [what is still downloading], whether a folder could not be looked in)."""
    found, coming, shut = {}, [], False
    for folder in (os.path.expanduser("~/Downloads"), os.getcwd()):
        try:
            names = os.listdir(folder)
        except OSError as error:
            shut = shut or isinstance(error, PermissionError)
            continue
        for name in names:
            path, low = os.path.join(folder, name), name.lower()
            if name.startswith(".") or ".osm" not in low:
                continue
            if low.endswith(".pbf") and os.path.isfile(path) and os.path.getsize(path):
                found[os.path.realpath(path)] = path
            elif re.search(r"\.pbf\.(download|crdownload|part|partial)$", low):
                coming.append(name)
    return sorted(found.values(), key=os.path.getmtime, reverse=True), coming, shut


def pick_file(given):
    files, coming, shut = state_files()
    if given is None:
        print("1. WHICH STATE FILE?\n")
        for i, path in enumerate(files, 1):
            print("  %d. %s, %s, from %s" % (i, shown(os.path.basename(path)), size_of(os.path.getsize(path)), time.strftime("%Y-%m-%d", time.localtime(os.path.getmtime(path)))))
        if not files:
            print("  There is no .osm.pbf file in your Downloads folder or in this one.")
            print("  Get your state's from https://download.geofabrik.de/ and wait until it is all there. Then press Ctrl and C, and run this again.")
            print("  Do you have it in another folder? Drag it here.")
        for name in coming:
            print("  (%s is still downloading: wait until it is done)" % shown(name))
        if shut:
            print("  (This window may not look in your Downloads folder. Drag the file here instead.)")
        print()

    def judge(text):
        if not text:
            raise Again("Type a number from the list, or drag the file into this window and press Enter.")
        path = numbered(text, files) or typed_path(text)
        if re.search(r"\.(download|crdownload|part|partial)$", path.lower()):
            raise Again("That file is still downloading. Wait until it is done, and run this again.")
        if not os.path.isfile(path):
            raise Again("There is no file there. Type a number from the list, or drag the file into this window and press Enter.")
        try:
            return path, walk(path), dated(path)
        except PermissionError:
            raise Again("This computer does not let me read that file. Move it into this project's folder and try again.")
    return asked(given, "Its number, or drag the file here, then Enter: ", judge)


CUT = "That file is not whole: it is still downloading, or was cut short. Wait until it is done, or download it again."
NOT_ONE = "That is not a map data file. It must be an .osm.pbf file, such as those from https://download.geofabrik.de/"


def walk(path):
    """Where each packed block of data is, as (from, bytes), read by the blocks' heads alone: quick, and it finds a file cut short."""
    size, at, out = os.path.getsize(path), 0, []
    if not size:
        raise Again(CUT)
    with open(path, "rb") as f:
        while at < size:
            f.seek(at)
            head = f.read(4)
            length = struct.unpack(">I", head)[0] if len(head) == 4 else 0
            if at == 0 and not 0 < length <= 65536:
                raise Again(NOT_ONE)
            try:
                kind, data = None, None
                for number, _, value in osm.fields(f.read(length)):
                    if number == 1 and not isinstance(value, int):
                        kind = bytes(value)
                    elif number == 3 and isinstance(value, int):
                        data = value
            except BROKEN:
                kind = None
            if at == 0 and kind != b"OSMHeader":
                raise Again(NOT_ONE)
            if kind is None or data is None or at + 4 + length + data > size:
                raise Again(CUT)
            if kind == b"OSMData":
                out.append((at + 4 + length, data))
            at += 4 + length + data
    if not out:
        raise Again(CUT)
    return out


def dated(path):
    try:
        day = osm.data_date(path)
    except BROKEN:
        raise Again(CUT)
    if not day:
        raise Again("That file does not say what day its data is from, and a map must. Get one from https://download.geofabrik.de/")
    return day


def area_of(path):
    """What the file covers, by its name: ILLINOIS of illinois-latest.osm.pbf."""
    name = re.sub(r"[-_ ]?(latest|\d{6,8})$", "", re.split(r"\.osm", os.path.basename(path), flags=re.I)[0], flags=re.I)
    return plain_name(name.replace("-", " ").replace("_", " "), 39) or "MY STATE"


# ---- The towns in it.
def unaccented(text):
    text = text.translate(str.maketrans({"\u00f8": "o", "\u00d8": "O", "\u0142": "l", "\u0141": "L", "\u0111": "d", "\u0110": "D", "\u00e6": "ae", "\u00c6": "AE", "\u00df": "ss"}))
    return "".join(c for c in unicodedata.normalize("NFKD", text) if not unicodedata.combining(c))


def folded(text):
    """A name with nothing left in it that people write in two ways."""
    words = re.sub(r"[^\w]+", " ", re.sub("['\u2019.]", "", unaccented(text).casefold())).split()
    return " ".join({"st": "saint", "ste": "sainte", "mt": "mount", "ft": "fort"}.get(w, w) for w in words)


def plain_name(text, most):
    text = "".join(c if 32 <= ord(c) < 127 else " " for c in unaccented(text))
    return " ".join(text.upper().split())[:most].strip()


class Place:
    """One the file names: `box` is its reach, south, west, north, east, and `mid` its middle."""
    def __init__(self, tags, mid=None, members=()):
        self.name, self.tags, self.mid, self.members, self.box, self.partly = tags["name"], tags, mid, members, None, False
        self.kind = tags.get("place") or tags.get("border_type") or ""
        self.keys = {folded(tags[k]) for k in ("name", "name:en", "alt_name", "short_name", "official_name") if k in tags} - {""}


def parts(raw):
    """One block taken apart: (words, groups, a function that makes degrees of its numbers)."""
    words, groups, grain, north, east = [], [], 100, 0, 0
    for number, _, value in osm.fields(raw):
        if number == 1:
            words = [bytes(v) for n, _, v in osm.fields(value) if n == 1]
        elif number == 2 and len(value):
            groups.append((value[0] >> 3, value))
        elif number == 17:
            grain = value
        elif number in (19, 20):
            value = value - (1 << 64) if value >> 63 else value
            north, east = (value, east) if number == 19 else (north, value)
    return words, groups, lambda lat, lon: ((north + grain * lat) * 1e-9, (east + grain * lon) * 1e-9)


COLUMNS = 100000


def cell(north, east):
    return osm.np.floor(north / CELL) * COLUMNS + osm.np.floor(east / CELL)


class StateFile:
    """The file and every named place in it. Read whole once; a border's reach then takes only the blocks that hold it."""
    def __init__(self, path, blocks):
        self.path, self.blocks, self.places, self.cells = path, blocks, [], set()
        self.firsts = {"nodes": [], "ways": []}               # (its first number, which block), as the file has them.
        whole, done = sum(size for _, size in blocks), 0
        try:
            with open(path, "rb") as f:
                for i, (_, size) in enumerate(blocks):
                    progress("Looking through the file for its towns. This can take a minute.", done / whole)
                    self.look(i, self.raw(f, i))
                    done += size
        except BROKEN:
            raise Stop("That file is damaged inside. Download it again.")
        progress("Looking through the file for its towns. This can take a minute.", 1)

    def raw(self, f, i):
        f.seek(self.blocks[i][0])
        for number, _, value in osm.fields(f.read(self.blocks[i][1])):
            if number == 1:
                return bytes(value)
            if number == 3:
                return zlib.decompress(value)
        raise Stop("That file is packed in a way this cannot read. Get one from https://download.geofabrik.de/")

    def look(self, i, raw):
        words, groups, degrees = parts(raw)
        place = words.index(b"place") if b"place" in words else None
        for kind, group in groups:
            for number, _, value in osm.fields(group):
                if number == 2:                               # Many nodes in rows, a 0 after each one's words.
                    part = {n: v for n, _, v in osm.fields(value) if n in (1, 8, 9, 10)}
                    first = next(osm.fields(b"\0" + part[1][:10]))[2]
                    self.firsts["nodes"].append((first >> 1 ^ -(first & 1), i))
                    lat, lon = (osm.np.cumsum(osm.signed(osm.varints(part[n]))) for n in (8, 9))
                    self.cells.update(osm.np.unique(cell(*degrees(lat, lon))).tolist())
                    row = osm.varints(part.get(10, b"") if place is not None else b"")
                    if (row == place).any():                  # Most blocks have none: not worth taking apart.
                        at, pairs, row = 0, {}, iter(row.tolist())
                        for key in row:
                            if key:
                                pairs[key] = next(row)
                                continue
                            if place in pairs:
                                self.keep_node(words, pairs, degrees(int(lat[at]), int(lon[at])))
                            at, pairs = at + 1, {}
                elif number == 1:
                    part = {n: v for n, _, v in osm.fields(value)}
                    node, lat, lon = (part[n] >> 1 ^ -(part[n] & 1) for n in (1, 8, 9))
                    self.firsts["nodes"].append((node, i))
                    self.cells.add(int(cell(*degrees(lat, lon))))
                    self.keep_node(words, pairs_of(part), degrees(lat, lon))
                elif number == 3:                             # The first way is enough to know the block by.
                    self.firsts["ways"].append((next(v for n, _, v in osm.fields(value) if n == 1), i))
                    break
                elif number == 4 and b"administrative" in words:
                    part = {n: v for n, _, v in osm.fields(value)}
                    tags = tags_of(words, pairs_of(part))
                    if tags.get("boundary") == "administrative" and tags.get("name") and 9 in part and 10 in part:
                        members = osm.np.cumsum(osm.signed(osm.varints(part[9])))[osm.varints(part[10]) == 1]
                        self.places.append(Place(tags, None, members.tolist()))

    def keep_node(self, words, pairs, mid):
        tags = tags_of(words, pairs)
        if tags.get("place") in REACH and tags.get("name"):
            self.places.append(Place(tags, mid))

    def bare(self, box):
        """The share of the box where the file has no point at all: past its edge, whatever its head says it covers, or open water or empty land."""
        south, west, north, east = (v / CELL for v in box)
        none = 0
        for row in range(math.floor(south), math.ceil(north)):
            for column in range(math.floor(west), math.ceil(east)):
                if row * COLUMNS + column not in self.cells:
                    none += (min(north, row + 1) - max(south, row)) * (min(east, column + 1) - max(west, column))
        return none / ((north - south) * (east - west))

    def holding(self, kind, wanted):
        """The blocks that hold these numbers; every one of the kind, if the file is not in their order."""
        firsts = self.firsts[kind]
        if any(a[0] > b[0] for a, b in zip(firsts, firsts[1:])):
            return sorted({i for _, i in firsts})
        numbers = [n for n, _ in firsts]
        return sorted({firsts[at - 1][1] for at in (bisect.bisect_right(numbers, w) for w in wanted) if at})

    def reaches(self, borders):
        """Gives each border its box: its ways' nodes, wherever they are in the file."""
        ways, nodes, np = {}, {}, osm.np
        wanted = {w for b in borders for w in b.members}
        with open(self.path, "rb") as f:
            for i in self.holding("ways", wanted):
                for _, group in parts(self.raw(f, i))[1]:
                    for number, _, value in osm.fields(group):
                        if number == 3:
                            part = {n: v for n, _, v in osm.fields(value) if n in (1, 8)}
                            if part[1] in wanted and 8 in part:
                                ways[part[1]] = np.cumsum(osm.signed(osm.varints(part[8])))
            need = np.unique(np.concatenate(list(ways.values()))) if ways else np.zeros(0, np.int64)
            for i in self.holding("nodes", need.tolist()):
                _, groups, degrees = parts(self.raw(f, i))
                for _, group in groups:
                    for number, _, value in osm.fields(group):
                        if number == 2:
                            part = {n: v for n, _, v in osm.fields(value) if n in (1, 8, 9)}
                            node, lat, lon = (np.cumsum(osm.signed(osm.varints(part[n]))) for n in (1, 8, 9))
                            for at in np.flatnonzero(np.isin(node, need)).tolist():
                                nodes[int(node[at])] = degrees(int(lat[at]), int(lon[at]))
                        elif number == 1:
                            part = {n: v for n, _, v in osm.fields(value) if n in (1, 8, 9)}
                            node, lat, lon = (part[n] >> 1 ^ -(part[n] & 1) for n in (1, 8, 9))
                            nodes[node] = degrees(lat, lon)
        for border in borders:
            at = [nodes[n] for w in border.members if w in ways for n in ways[w].tolist() if n in nodes]
            if at:
                border.box = (min(a for a, _ in at), min(b for _, b in at), max(a for a, _ in at), max(b for _, b in at))
            border.partly = any(w not in ways or any(n not in nodes for n in ways[w].tolist()) for w in border.members)

    def towns(self, name):
        """Every place of that name, a border and the mark inside it as one, the biggest kind first."""
        same = [p for p in self.places if folded(name) in p.keys]
        marks, borders = [p for p in same if p.mid], [p for p in same if not p.mid]
        try:
            self.reaches(borders)
        except BROKEN:
            raise Stop("That file is damaged inside. Download it again.")
        borders = sorted((b for b in borders if b.box), key=lambda b: (b.box[2] - b.box[0]) * (b.box[3] - b.box[1]))
        order = list(REACH)
        marks.sort(key=lambda m: order.index(m.kind))         # A city before a neighbourhood of its name inside it.
        for i, mark in enumerate(marks):
            own, border = around(mark.mid, REACH[mark.kind]), border_of(mark, marks[i + 1:], borders)
            if not border:
                mark.box = own
                continue
            border.mid, border.kind = mark.mid, mark.kind
            border.tags = {**border.tags, **mark.tags}
            if border.partly:                                 # At the file's edge some of it may be missing.
                border.box = tuple(f(a, b) for f, a, b in zip((min, min, max, max), border.box, own))
        for border in borders:
            border.mid = border.mid or ((border.box[0] + border.box[2]) / 2, (border.box[1] + border.box[3]) / 2)
        return sorted((p for p in marks + borders if p.box), key=lambda p: order.index(p.kind) if p.kind in order else len(order))


def misfit(mark, border):
    """How badly a border suits a mark inside it: 0 for its own kind, 1 where the border's level says so, 2 where nothing does, 3 against its level."""
    level = border.tags.get("admin_level", "")
    if border.kind == mark.kind:
        return 0
    if not re.fullmatch(r"[0-9]{1,2}", level):
        return 2
    return 1 if (int(level) >= 9) == (mark.kind in INSIDE) else 3


def border_of(mark, smaller, borders):
    """The border of `mark` among those of its name, smallest first, or None. `smaller` are the marks still to come."""
    def free(place):
        return [b for b in borders if not b.mid and b.box[0] <= place.mid[0] <= b.box[2] and b.box[1] <= place.mid[1] <= b.box[3]]

    holds = free(mark)
    if not holds:
        return None
    best = min(misfit(mark, b) for b in holds)
    fits = [b for b in holds if misfit(mark, b) == best]
    rivals = [misfit(other, fits[0]) for other in smaller if fits[0] in free(other)]
    if len(fits) == 1:                                        # A lone border that suits a smaller place better is that one's.
        return None if any(m < best for m in rivals) else fits[0]
    return fits[min(sum(m <= best for m in rivals), len(fits) - 1)]    # One inside the other, and nothing to tell them apart: the smaller are for the smaller places.


def pairs_of(part):
    return dict(zip(osm.varints(part.get(2, b"")).tolist(), osm.varints(part.get(3, b"")).tolist()))


def tags_of(words, pairs):
    return {words[k].decode("utf-8", "replace"): words[v].decode("utf-8", "replace") for k, v in pairs.items()}


# ---- Where a town is, in words and in degrees.
def widened(box, miles):
    up = miles * MILE
    aside = up / max(0.05, math.cos(math.radians(max(abs(box[0]), abs(box[2])))))
    return max(-85, box[0] - up), max(-180, box[1] - aside), min(85, box[2] + up), min(180, box[3] + aside)


def around(mid, miles):
    return widened(mid + mid, miles)


def away(one, other):
    """(miles north, miles east) from one to the other."""
    return (other[0] - one[0]) / MILE, (other[1] - one[1]) / MILE * math.cos(math.radians(one[0]))


def across(box):
    north, east = away(((box[0] + box[2]) / 2, box[1]), ((box[0] + box[2]) / 2 + box[2] - box[0], box[3]))
    return "%d by %d miles (%d by %d km)" % tuple(max(1, round(v)) for v in (east, north, east * 1.609, north * 1.609))


def heading(north, east):
    return ("north", "north east", "east", "south east", "south", "south west", "west", "north west")[round(math.degrees(math.atan2(east, north)) / 45) % 8]


def told_apart(place, others, places):
    """A line that says which one this is: its kind, its county if the file has it, and what bigger place is near."""
    line = "%s, %s, about %s" % (shown(place.name), shown(place.kind.replace("_", " ")) or "an area with a border", across(place.box))
    county = next((place.tags[k] for k in ("is_in:county", "gnis:County", "gnis:county_name", "addr:county") if place.tags.get(k)), None)
    if county:
        line += ", in %s" % shown(county if "count" in county.lower() else county + " County")
    near = [(math.hypot(*away(p.mid, place.mid)), p) for p in places if p.mid and p.kind in ("city", "town") and not p.keys & place.keys]
    if near:
        miles, base = min(near, key=lambda n: n[0])
        return line + (", next to %s" % shown(base.name) if miles < 1.5 else ", %d miles %s of %s" % (round(miles), heading(*away(base.mid, place.mid)), shown(base.name)))
    middle = tuple(sum(p.mid[i] for p in others) / len(others) for i in (0, 1))
    return line + ", the one to the %s" % heading(*away(middle, place.mid))


def pick_town(state, given, which):
    if given is None:
        print("\n2. WHICH TOWN?\n")
    known = {}
    for place in state.places:
        for key in place.keys:
            known.setdefault(key, place.name)
    offered = []

    def judge(text):
        text = numbered(text, offered) or text
        found = state.towns(text) or (state.towns(text.partition(",")[0]) if "," in text else [])
        if found:
            return found
        key = folded(text.partition(",")[0])
        near = difflib.get_close_matches(key, known, 6, 0.7) + sorted(k for k in known if len(key) > 2 and k.startswith(key))
        offered[:] = [known[k] for k in dict.fromkeys(near)][:8]
        if offered:
            raise Again("There is no %s in this file. Did you mean one of these?\n%s\nType its number, or another name."
                        % (shown(text) or "such town", "\n".join("  %d. %s" % (i, shown(n)) for i, n in enumerate(offered, 1))))
        raise Again("There is no %s in this file. Check how it is spelled, or that this is the right state's file." % (shown(text) or "such town"))
    found = asked(given, "Its name, then Enter: ", judge)
    if len(found) == 1:
        return found[0]
    lines = "There are %d of that name:\n%s" % (len(found), "\n".join("  %d. %s" % (i, told_apart(p, found, state.places)) for i, p in enumerate(found, 1)))
    if which is None:
        print("\n%s\n" % lines)

    def choose(text):
        place = numbered(text, found)
        if place:
            return place
        raise Again("Type a number from 1 to %d." % len(found) if which is None else lines + "\nSay which with --which and its number.")
    return asked(which, "Which one? Its number, then Enter: ", choose)


def squares_in(box):
    return sum((c1 - c0 + 1) * (r1 - r0 + 1) for c0, r0, c1, r1 in (map_pack.squares_of(box, z) for z in range(ZOOMS[0], ZOOMS[1] + 1)))


def pick_reach(place, given):
    """(the choice, its words, its box, how many squares). One too big to draw is told so, with a smaller one."""
    name = shown(place.name)
    choices = {"town": ("%s itself" % name, widened(place.box, EDGE)),
               "ten": ("%s and about %d miles (%d km) round it" % (name, ROUND, round(ROUND * 1.609)), widened(place.box, ROUND)),
               "middle": ("the middle of %s, %d miles (%d km) each way" % (name, ROUND, round(ROUND * 1.609)), around(place.mid, ROUND))}
    fits = {k: squares_in(box) <= SQUARES_MOST for k, (_, box) in choices.items()}
    smaller = next(k for k in ("town", "middle") if fits[k])
    if given is None:
        print("\nHOW MUCH OF IT?\n")
        for i, k in enumerate(("town", "ten"), 1):
            print("  %d. %s: about %s" % (i, choices[k][0], across(choices[k][1])))
        print()

    def judge(text):
        k = numbered(text, ("town", "ten")) or text.lower()
        if k not in choices:
            raise Again("Type 1 or 2." if given is None else "--around is town, ten or middle.")
        if fits[k]:
            return k
        much = "That is too big for one map: about %s." % across(choices[k][1])
        if given is not None:
            raise Again("%s Use --around %s: %s." % (much, smaller, choices[smaller][0]))
        print("\n%s" % much)
        if asked(None, "Make %s instead? yes or no: " % choices[smaller][0], yes_or_no):
            return smaller
        raise Again("Pick another, or press Ctrl and C to stop.")
    picked = asked(given, "1 or 2, then Enter: ", judge)
    return (picked,) + choices[picked] + (squares_in(choices[picked][1]),)


# ---- The card.
def mounts():
    """(folder, kind, whether it may be written) for all that is mounted, from the computer's own list."""
    out = []
    for line in os.fsdecode(subprocess.check_output(["mount"], stderr=subprocess.DEVNULL)).split("\n"):
        found = re.match(r"^.*? on (/.*) type (\S+) \(([^()]*)\)$", line) or re.match(r"^.*? on (/.*) \((\w+)([^()]*)\)$", line)
        if found:
            words = re.split(r"[, ]+", found[3])
            out.append((found[1], found[2], not {"ro", "read-only"} & set(words)))
    return out


def card_roots():
    if sys.platform == "darwin":
        return ["/Volumes"]
    return ["/media/%s" % getpass.getuser(), "/run/media/%s" % getpass.getuser()]


def own_disk(folder):
    return os.stat(folder).st_dev == os.stat("/").st_dev


def cards():
    """([cards a board can read], [others that may be cards]) as (folder, may be written). Never the computer's own disk."""
    good, other = [], []
    try:
        there = mounts()
    except (OSError, subprocess.SubprocessError):
        return [], []
    for folder, kind, writable in there:
        try:
            if os.path.dirname(folder) not in card_roots() or own_disk(folder):
                continue
        except OSError:
            continue
        if kind in FAT:
            good.append((folder, writable))
        elif kind in NOT_FAT:
            other.append((folder, writable))
    return good, other


def pick_card(given):
    """The card's folder, or None for no card."""
    if given is None:
        print("\n3. WHICH CARD?\n")
    seen = [None, None]

    def show():
        seen[:] = cards()
        if given is not None:
            return
        for i, (folder, _) in enumerate(seen[0], 1):
            print("  %d. %s, %s, %s free" % (i, shown(os.path.basename(folder)), size_of(shutil.disk_usage(folder).total), size_of(shutil.disk_usage(folder).free)))
        for folder, _ in seen[1]:
            print("  (%s cannot be used: the boards read only a card formatted FAT32)" % shown(os.path.basename(folder)))
        if not seen[0]:
            print("  There is no card here that I can use. Put it in the computer and press Enter to look again.")
        print("  0. No card: leave the files in a folder on this computer\n")

    def judge(text):
        if text.lower() in ("0", "none"):
            return None
        if not text:
            show()
            raise Again("Type a number from the list.")
        path = numbered(text, [c[0] for c in seen[0]]) or typed_path(text)
        here = {os.path.realpath(folder): (folder, writable) for folder, writable in seen[0]}.get(os.path.realpath(path))
        if not here:
            if os.path.realpath(path) in [os.path.realpath(folder) for folder, _ in seen[1]]:
                raise Again("That card is not formatted FAT32, and the boards read no other. This does not format cards: use another one, or type 0 for no card.")
            raise Again("That is not a card I can see. Type a number from the list, or 0 for no card." if given is None
                        else "That is not a card this can see. Put the card in and give its own folder, or use --card none.")
        if not os.path.isdir(here[0]):
            raise Again("That card is gone. Put it in again and press Enter.")
        trouble = write_trouble(here[0]) if here[1] else "locked"
        if trouble == "full":
            raise Again("That card is full. Make room on it, or use another one.")
        if trouble:
            raise Again("That card cannot be written. If it is in a holder with a small switch on its side, slide the switch off LOCK, put it in again and press Enter.")
        return here[0]
    show()
    return asked(given, "Its number, then Enter: ", judge)


def write_trouble(folder):
    """Why a card cannot be written, "full" or "locked", or "" if it can."""
    trial = os.path.join(folder, "lookout-trial.part")
    if os.path.exists(trial):
        return ""                                             # Somebody else's, however unlikely: left alone.
    try:
        try:
            with open(trial, "wb") as f:
                f.write(b"trial")
        finally:
            if os.path.exists(trial):
                os.remove(trial)
        return ""
    except OSError as error:
        return "full" if error.errno == errno.ENOSPC else "locked"


def pick_list(given, own):
    """(the person's own list, a plain text file; its places), or None for none. `own` is how many such places the camera file there has now."""
    if given is None:
        print("\n4. A LIST OF YOUR OWN?\n")
        print("  A text file of places you want marked with a question mark. Without one, type no.")
        if own:
            print("  The camera file there now has %s of your own list. To keep %s, type yes and give that list again." % (places_said(own), "it" if own == 1 else "them"))
        print()
        if not asked(None, "Add one? yes or no: ", yes_or_no):
            return None

    def judge(text):
        if text.lower() in ("n", "no", "none"):
            return None
        path = os.path.abspath(typed_path(text)) if text else ""
        if not os.path.isfile(path):
            raise Again("There is no file there. Drag your list into this window and press Enter, or type no to go on without it.")
        try:
            with open(path, "rb") as f:
                start = f.read(4096)
            if start.startswith((b"{\\rtf", b"PK\3\4", b"%PDF")) or b"\0" in start:    # A word processor's or a spreadsheet's own form.
                raise Again("That file is not plain text. In TextEdit choose Format, Make Plain Text, and save it again. From a spreadsheet, save it as CSV.\n"
                            "Then drag the new file in, or type no to go on without it.")
            return path, make_cameras.spots_in(path)
        except ValueError as why:
            raise Again("That list cannot be used: %s.\nEach line is one place, latitude first, such as 0.501,0.502\n"
                        "Mend the list, save it, and drag it in again, or type no to go on without it." % why)
        except OSError:
            raise Again("This computer does not let me read that file. Move it into this project's folder and try again.")
    return asked(given, "Drag your list here, then Enter: ", judge)


def places_said(count):
    return "%d place%s" % (count, "" if count == 1 else "s")


def area_on(folder):
    """The area a folder's cameras.cam is of: "" if it has none, "another place" if it does not say."""
    try:
        with open(os.path.join(folder, make_cameras.NAME), "rb") as f:
            found = re.search(rb"^area=([ -~]+)$", f.read(make_cameras.BLOCK), re.M)
    except OSError:
        return ""
    return found[1].decode("ascii") if found else "another place"


def spots_on(folder):
    """How many places of a person's own list a folder's cameras.cam has."""
    try:
        with open(os.path.join(folder, make_cameras.NAME), "rb") as f:
            found = re.search(rb"^unconfirmed=([0-9]{1,9})$", f.read(make_cameras.BLOCK), re.M)
    except OSError:
        return 0
    return int(found[1]) if found else 0


# ---- Making both, with the tools' own code.
class Listener(io.StringIO):
    """Takes what a tool prints: its lines are kept, and those that say how far it is are told in plain words."""
    def __init__(self, tell):
        io.StringIO.__init__(self)
        self.lines, self.tell, self.rest = [], tell, ""

    def write(self, text):
        *whole, self.rest = (self.rest + text).split("\n")
        for line in whole:
            self.lines.append(line)
            self.tell(line)
        return len(text)


def ran(tool, argv, tell=lambda line: None):
    """(whether it was made, its lines) of a tool's own main."""
    heard = Listener(tell)
    try:
        with redirect_stdout(heard):
            code = tool.main(argv)
    except SystemExit as error:                               # A tool's word on how to call it is no use to a person.
        code = 1
        heard.lines.append("not made: %s" % (error.code if isinstance(error.code, str) and error.code != tool.__doc__ else "the tool did not take what it was given"))
    except MemoryError:
        raise Stop("This computer has too little memory for that. Pick a smaller area.")
    except BROKEN:
        raise Stop("That file could not be read to its end. Download it again.")
    return not code, heard.lines


def why_not(lines):
    said = next((line for line in reversed(lines) if line.startswith("not made: ")), "not made: the tool did not say why")[10:]
    if "No space left" in said:
        return "this computer's disk is full. Make room on it, and run this again"
    return shown(said)


def left_over(folder):
    """The work folders in `folder` that runs cut off left there: each with this helper's own file in it, and the number of a program that runs no more."""
    left = []
    for name in os.listdir(folder) if os.path.isdir(folder) else ():
        number = re.fullmatch(re.escape(WORK) + r"([0-9]{1,9})", name)
        if number and os.path.isfile(os.path.join(folder, name, OURS)):
            try:
                os.kill(int(number[1]), 0)                    # Sends nothing: only asks whether it runs.
            except ProcessLookupError:
                left.append(os.path.join(folder, name))
            except OSError:
                pass
    return left


def held_by(folders):
    """Bytes the files in them take."""
    return sum(os.lstat(os.path.join(at, name)).st_size for folder in folders for at, _, names in os.walk(folder) for name in names)


def draw_map(path, name, box, folder):
    steps = ZOOMS[1] - ZOOMS[0] + 1
    out = sys.stdout

    def tell(line):
        step = re.match(r"zoom (\d+): ", line)
        words = None
        if " squares to draw" in line:
            words = "Reading the streets, parks and water. This is the slow part."
        elif " ways to draw" in line:
            words = "Drawing it, in %d steps." % steps
        elif step:
            words = "  step %d of %d done" % (int(step[1]) - ZOOMS[0] + 1, steps)
        elif line.startswith("pack "):
            words = "Packing it into one file, and checking that."
        if words:
            print(words, file=out)
            out.flush()
    work, file_name = os.path.join(folder, WORK + str(os.getpid())), map_pack.folder_for(name) + ".map"
    try:
        os.makedirs(work, exist_ok=True)
        open(os.path.join(work, OURS), "w").close()
        made, lines = ran(make_map, [path, name, "--box"] + ["%.5f" % v for v in box] + ["--zooms", "%d-%d" % ZOOMS, "--out", work], tell)
        if not made:
            raise Stop("The map was not made: %s." % why_not(lines))
        os.replace(os.path.join(work, file_name), os.path.join(folder, file_name))
    finally:
        shutil.rmtree(work, ignore_errors=True)
    return os.path.join(folder, file_name)


def in_a_row(items):
    return " and ".join([", ".join(items[:-1])] * (len(items) > 1) + items[-1:])


def list_cameras(path, area, folder, own=None):
    """(the file, or None where none is mapped; what the tool counted, in its words; how many it left out, being mapped as ways). `own` is a person's own list."""
    made, lines = ran(make_cameras, [area, path] + (["--spots", own] if own else []) + ["--out", folder])
    target = os.path.join(folder, make_cameras.NAME)
    ways = sum(int(m) for line in lines for m in re.findall(r"(\d+) [^,:]*?\bas ways\b", line))
    if not made:
        if any(re.match(r"not made: no .*\bmapped\b", line) for line in lines):
            return None, "", ways
        raise Stop("The camera file was not made: %s." % why_not(lines))
    said = next((line[len(target) + 1:] for line in lines if line.startswith(target + ":")), "")
    counts = [m[0] for m in (re.match(r"\d+ [a-z][a-z' -]*?(?:readers?|cameras?)\b", part.strip()) for part in said.split(",")) if m]
    counts = counts[:1] + [c for c in counts[1:] if not c.startswith("0 ")]    # That there is no plate reader is said; of the other kinds only what there is.
    counts = [re.sub(r"^(1 .*)s$", r"\1", c) for c in counts]
    return target, in_a_row(counts) or "the marks", ways


def marked_in(path, box):
    """(plate readers, police and city cameras, places of a person's own list) the file has in the box, or None if it cannot be told."""
    try:
        with open(path, "rb") as f:
            data = f.read()
        (west, north), (east, south) = make_cameras.share(box[2], box[1]), make_cameras.share(box[0], box[3])
        kinds = [kind for x, y, kind in make_cameras.marks(data) if west <= x <= east and north <= y <= south]
        return tuple(kinds.count(kind) for kind in (make_cameras.PLATE_READER, make_cameras.POLICE, make_cameras.UNCONFIRMED))
    except (AttributeError, OSError) + BROKEN:
        return None


def to_card(tool, path, card, what):
    """One finished file onto the card, by the tool's own copying, which gives it its name only once it is read back."""
    print("Putting %s on the card, and reading it back." % what)
    kept = "The finished files are safe in %s. Put the card in and copy them into its maps folder, or run this again." % shown(os.path.dirname(path))
    if card not in [folder for folder, _ in cards()[0]]:      # A card that is gone may leave its folder behind, on the computer's own disk.
        raise Stop("The card is gone, so %s is not on it. %s" % (what, kept))
    try:
        tool.to_card(path, card)
    except ValueError as error:
        raise Stop("%s is not on the card: %s. %s" % (what.capitalize(), error, kept))
    except OSError as error:
        there = card in [folder for folder, _ in cards()[0]]
        why = {errno.ENOSPC: "The card is full", errno.EROFS: "The card is locked", errno.EACCES: "The card may not be written", errno.EPERM: "The card may not be written"}
        pulled = "" if error.errno in why else " A file ending in .part may be left on it: a board passes it by, and the next run clears it away."
        raise Stop("%s, so %s is not on it. %s%s" % (why.get(error.errno, "The card would not take it (%s)" % shown(error.strerror or "no reason given").lower() if there else "The card was pulled out"), what, kept, pulled))


# ---- All of it.
def minutes(low, high):
    low, high = max(1, round(low / 60)), max(1, math.ceil(high / 60))
    return "%d to %d minutes" % (low, high) if high > low else "about a minute"


def ready(folder, need, where, more=0):
    """Whether `folder`'s disk has the room, with `more` that will be cleared first; says so if not."""
    while not os.path.isdir(folder):
        folder = os.path.dirname(folder)
    free = shutil.disk_usage(folder).free + more
    if free < need:
        raise Stop("There is not enough room on %s: it needs %s and has %s. Make room, or pick a smaller area." % (where, size_of(need), size_of(free)))
    return size_of(free)


def helped(options, on_card):
    print("This makes a map for your Lookout, and marks the plate readers and the police and city cameras\nvolunteers have mapped. Four questions, and how much of the town you want.\nTo stop at any time, hold Ctrl and press C.\n")
    path, blocks, day = pick_file(options.file)
    print()
    state = StateFile(path, blocks)
    if not state.places:
        raise Stop("That file has no towns in it. Get your whole state's file from https://download.geofabrik.de/")
    place = pick_town(state, options.town, options.which)
    _, words, box, squares = pick_reach(place, options.around)
    card = pick_card(options.card)

    area, name = area_of(path), plain_name(options.name or place.name, map_pack.NAME_MOST) or "MY MAP"
    folder = os.path.abspath(os.path.expanduser(options.out or os.path.join(ROOT, "lookout-maps")))
    if any((os.path.realpath(folder) + os.sep).startswith(os.path.realpath(c) + os.sep) for c, _ in sum(cards(), [])):
        raise Stop("The folder for the finished files must be on this computer, not on the card.")
    file_name = map_pack.folder_for(name) + ".map"
    maps = os.path.join(card, "maps") if card else folder
    if card and os.path.lexists(maps) and not os.path.isdir(maps):
        raise Stop("The card has a file named maps, where its folder of maps must be. Rename that file, or take it off the card, and run this again.")
    marks = True
    held = area_on(maps) if card else ""
    if held and plain_name(held, 39) != area:                 # By hand the name may have been given in small letters.
        print("\nThe card has a camera file already, for %s. A card holds one, and yours is for %s." % (held, area))
        choice = {"replace": "yes", "keep": "no"}.get(options.cameras, options.cameras)
        marks = asked(choice, "Replace it? yes, or no to keep it and add only the map: ", yes_or_no)
    own = spots_on(maps) if marks else 0
    listed = pick_list(options.spots, own) if marks else None

    left = left_over(folder)
    on_disk, card_need = squares * map_pack.SQUARE_BYTES * 11 // 10 + 2 * squares * CARD_A_SQUARE, squares * CARD_A_SQUARE + 2000000
    free = ready(folder, on_disk, "this computer", held_by(left))
    card_free = ready(card, card_need, "the card") if card else ""
    if card and os.path.isdir(maps):
        others = make_map.held(maps, file_name)
        if len(others) >= map_pack.PACKS_MOST:
            raise Stop("The card has %d maps, and a board reads %d. Take one out of its maps folder first." % (len(others), map_pack.PACKS_MOST))
    seconds = os.path.getsize(path) / 1e6 * SECONDS_A_MB + squares * SECONDS_A_SQUARE
    print("\nHERE IS WHAT I WILL DO\n")
    print("  Map:     %s, about %s" % (words, across(box)))
    bare = state.bare(box)
    if bare < BARE:
        print("  Edge:    the map stops where your file stops: past the state line it is blank")
    else:
        print("  Edge:    YOUR FILE HAS NOTHING IN ABOUT %d%% OF THIS MAP. The map stops where your file stops: past the state line it is blank" % max(1, round(bare * 100)))
        print("           (open water and empty land count in that too)")
    if place.partly:
        print("  Border:  only part of the border of %s is in your file, so some of it may be missing from the map" % shown(place.name))
    print("  Marks:   %s" % ("the plate readers and police and city cameras mapped in the whole file (%s), not only the town" % area if marks else "none; the card keeps the file it has"))
    if listed:
        within = sum(1 for north, east in listed[1] if box[0] <= north <= box[2] and box[1] <= east <= box[3])
        print("  List:    %s, %s, %s of them on this map" % (shown(os.path.basename(listed[0])), places_said(len(listed[1])), within or "none"))
    print("  Goes to: %s%s" % ("the card %s, with a copy in " % shown(os.path.basename(card)) if card else "", shown(folder)))
    print("  Time:    probably %s. That is a guess: it depends on your computer" % minutes(seconds, seconds * 3))
    print("  Room:    up to %s on this computer while it draws (%s free)%s" % (size_of(on_disk), free, ", and up to %s on the card (%s free)" % (size_of(card_need), card_free) if card else ""))
    if os.path.exists(os.path.join(maps, file_name)):
        print("  There is a map called %s there already. The new one takes its place.\n  To keep both, answer no and run this again with --name \"ANOTHER NAME\" at the end." % file_name)
    if marks and held:
        print("  The camera file on the card is replaced by the new one.")
    if own and not listed:
        print("  The camera file there now has %s of your own list. The new one will not.\n  To keep %s, answer no, run this again and give it your list." % (places_said(own), "it" if own == 1 else "them"))
    print()
    if not options.yes and not asked(None, "Start? yes or no: ", yes_or_no):
        print("\nNothing was made, and nothing was changed.")
        return

    if left:
        print("\nClearing up what a run that was cut off left on this computer.")
        for each in left:
            shutil.rmtree(each, ignore_errors=True)
    print()
    camera_file, counts, ways = None, "", 0
    if marks:
        print("Looking for plate readers and cameras.")
        camera_file, counts, ways = list_cameras(path, area, folder, listed[0] if listed else None)
    map_file = draw_map(path, name, box, folder)
    if card:
        to_card(make_map, map_file, card, "the map")
        on_card.append("The map")
        if camera_file:
            to_card(make_cameras, camera_file, card, "the camera file")
            on_card.append("The camera file")

    print("\nDONE\n")
    print("  The map: %s, %s, with data of %s." % (name, size_of(os.path.getsize(map_file)), day))
    if camera_file:
        print("  In all of %s: %s." % (area, counts))
        if "police" not in counts and "city" not in counts:
            print("  No police or city camera is mapped there with who runs it, so your map has none of those marks.")
        here = marked_in(camera_file, box)
        if here:
            on_map = ["%d plate reader%s" % (here[0], "" if here[0] == 1 else "s") if here[0] else "no plate readers"]
            on_map += ["%d police or city camera%s" % (here[1], "" if here[1] == 1 else "s")] * (here[1] > 0) + ["%s of your list" % places_said(here[2])] * (here[2] > 0)
            print("  On your map: %s." % in_a_row(on_map))
        if listed:
            added = spots_on(folder)
            print("  Your list: %s added%s." % (places_said(added), ", %d left out: at a mapped camera, or in the list twice" % (len(listed[1]) - added) if added < len(listed[1]) else ""))
    elif marks:
        print("  No plate reader or police or city camera is marked %sin all of %s, so there is no file of them%s." % ("as a point " if ways else "", area, ", and the one on the card is as it was" if held else ""))
        if listed:
            print("  So your list was not added either: it goes into that file.")
    if ways:
        print("  Left out: %d mapped as an outline and not as a point." % ways)
    if marks:
        print("  Volunteers map these. None marked does not mean none there.")
    both = "both files" if camera_file else "that file"
    print("\nWHAT TO DO NOW\n")
    if card:
        print("  Eject the card, put it in the board, and restart the board. DRIVE shows the map once you are in it.")
        print("  For a second board, copy %s from %s\n  into the folder named maps on its card." % (both, shown(folder)))
    else:
        print("  The files are in %s" % shown(folder))
        print("  On the board's card, open the folder named maps (make it if there is none) and copy in\n  %s%s." % (file_name, " and " + make_cameras.NAME if camera_file else ""))
        print("  Then eject the card, put it in the board, and restart the board.")
    print("\nMap data (C) OpenStreetMap contributors, openstreetmap.org/copyright")


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter, usage="python3 tools/map_helper.py", allow_abbrev=False)
    for name in ("--file", "--town", "--which", "--card", "--spots", "--name", "--out"):
        parser.add_argument(name, help=argparse.SUPPRESS)
    parser.add_argument("--around", choices=("town", "ten", "middle"), help=argparse.SUPPRESS)
    parser.add_argument("--cameras", choices=("replace", "keep"), help=argparse.SUPPRESS)
    parser.add_argument("--yes", action="store_true", help=argparse.SUPPRESS)
    options, on_card = parser.parse_args(argv), []

    def left():
        return " %s is on the card already, whole." % " and ".join(on_card).capitalize() if on_card else " Nothing was left half made on the card."
    out, before = sys.stdout, {}

    def stopping(*_):
        """Ctrl-C, or the window closed: said at once, and nothing cuts the clearing up short."""
        for number in before:
            signal.signal(number, signal.SIG_IGN)
        try:
            print("\n\nStopping, and clearing up.", file=out, flush=True)
        except (OSError, RuntimeError):                       # The window is gone, or was in the middle of a line.
            pass
        raise KeyboardInterrupt
    try:
        for number in (signal.SIGINT, signal.SIGTERM, getattr(signal, "SIGHUP", signal.SIGTERM)):
            if signal.getsignal(number) not in (signal.SIG_IGN, stopping):
                before[number] = signal.signal(number, stopping)
        if hasattr(sys.stdout, "reconfigure"):
            sys.stdout.reconfigure(errors="replace")
        needs()
        helped(options, on_card)
        return 0
    except Stop as why:
        print("\n%s" % why)
    except KeyboardInterrupt:
        print("\nStopped.%s" % left())
        return 130
    except EOFError:
        print("\n\nThere was no answer, so this stopped.%s" % left())
    except OSError as error:
        print("\nThis computer refused something: %s.%s Run this again."
              % ("its disk is full; make room first" if error.errno == errno.ENOSPC else shown(error.strerror or "no reason given").lower(), left()))
    except Exception as error:                                # Whatever nobody thought of: still no wall of code.
        print("\nSomething went wrong that this does not know (%s: %s).%s" % (type(error).__name__, shown(str(error))[:200], left()))
    finally:
        for number, was in before.items():
            signal.signal(number, was)
    return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
