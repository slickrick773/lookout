#!/usr/bin/env python3
"""Map packs for the manager's card: make one, check one, and say what a card's maps folder holds.

    map_pack.py make FOLDER --name "NAME" --source-date YYYY-MM-DD [--box SOUTH WEST NORTH EAST]
                            [--style STYLE] [--credit "WHOSE MAP IT IS"] [--zip]
    map_pack.py check PATH [PATH ...]
    map_pack.py list PATH

A pack is one region's squares in a folder of its own, with a few lines that say what it is:

    <folder>/pack.txt                       the manifest, below
    <folder>/<zoom>/<column>/<row>.565      the squares, as src/manager_map.h reads them

It goes on the card as maps/<folder>, beside any others: each keeps its own squares, so two packs
that share an edge, or a whole square at a shallow zoom, never write over one another, and a pack
is taken off the card by deleting its folder. The board reads every pack.txt at a start
(src/manager_packs.h) and asks a square only of the packs whose bounds hold it. A maps folder
with squares and no pack.txt, as cards had before packs, is read as it always was.

pack.txt is plain text, at most 1,024 bytes, a line each of key=value, the first line first:

    lookout-map-pack=1          the format; a board refuses a number it does not know
    name=MADE-UP TOWN           the maker's name for it, up to 24 characters
    south= west= north= east=   its bounds in degrees; it holds every square they touch
    zooms=11-16                 the zooms it has squares at (numbers and ranges, with commas)
    squares=192                 how many squares
    bytes=25165824              what they come to (131,072 each)
    source-date=2026-12-20      the day the map's data is from
    style=LOOKOUT DARK 1        how it is drawn, up to 16 characters
    credit=(C) ...              the line the page must show, up to 39 characters

make writes pack.txt into FOLDER, which already holds squares (from render_squares.py or
make_squares.py), and then checks it. The bounds are the --box the squares were drawn for; with
none they are worked out from the squares there are. The credit is FOLDER's credit.txt unless
given. --zip also writes the pack as a zip beside FOLDER, to hand to someone: it unpacks to one
folder, to be put in the card's maps folder.

check takes a pack's folder, a pack's zip, or a maps folder (a card's, or a copy of one) and holds
each pack against its manifest: squares missing, squares of the wrong size, squares it does not
say it has. It ends 1 if anything is wrong. list says what a maps folder holds, a line a pack.

A pack is a rectangle, and one that would cross the line where east meets west is made as two.
Nothing is fetched and nothing outside the folders named is written. Only the standard library.
"""
import math
import os
import sys
import zipfile

SIDE = 256
SQUARE_BYTES = SIDE * SIDE * 2
DEEPEST = 18
FURTHEST = 85.05112878
FORMAT = 1
MANIFEST = "pack.txt"
MANIFEST_MOST = 1024
NAME_MOST = 24
FOLDER_MOST = 24
STYLE_MOST = 16
CREDIT_MOST = 39
PACKS_MOST = 16                                               # What the board reads at a start.
KEYS = ("name", "south", "west", "north", "east", "zooms", "squares", "bytes", "source-date", "style", "credit")


# ---- The squares' arithmetic, as tools/render_squares.py and src/manager_map.h have it.
def world(lat, lon, zoom):
    size = 256.0 * (1 << zoom)
    lat = math.radians(max(-FURTHEST, min(FURTHEST, lat)))
    return (lon + 180.0) / 360.0 * size, (1 - math.asinh(math.tan(lat)) / math.pi) / 2 * size


def squares_of(box, zoom):
    """(first column, first row, last column, last row) of the squares the box touches: (south, west, north, east)."""
    x0, y0 = world(box[2], box[1], DEEPEST)
    x1, y1 = world(box[0], box[3], DEEPEST)
    most = (1 << DEEPEST) - 1
    down = DEEPEST - zoom                                     # Worked out once at the deepest zoom, as the board does.
    return tuple(max(0, min(most, int(v) // SIDE)) >> down for v in (x0, y0, x1, y1))


def place(x, y, zoom):
    """Degrees north and east of a pixel of the whole map."""
    size = 256.0 * (1 << zoom)
    return math.degrees(math.atan(math.sinh(math.pi * (1 - 2 * y / size)))), x / size * 360.0 - 180.0


# ---- The manifest.
def zooms_text(zooms):
    out, zooms = [], sorted(set(zooms))
    at = 0
    while at < len(zooms):
        end = at
        while end + 1 < len(zooms) and zooms[end + 1] == zooms[end] + 1:
            end += 1
        out.append(str(zooms[at]) if end == at else "%d-%d" % (zooms[at], zooms[end]))
        at = end + 1
    return ",".join(out)


def zooms_of(text):
    zooms = set()
    for part in text.split(","):
        low, dash, high = part.strip().partition("-")
        if not low.isdigit() or (dash and not high.isdigit()):
            raise ValueError("zooms are numbers and ranges, as 11-16 or 8,11-16")
        low, high = int(low), int(high) if dash else int(low)
        if low > high or high > DEEPEST:
            raise ValueError("zooms run from 0 to %d" % DEEPEST)
        zooms.update(range(low, high + 1))
    if not zooms:
        raise ValueError("no zooms")
    return sorted(zooms)


def manifest_text(pack):
    lines = ["lookout-map-pack=%d" % FORMAT, "name=%s" % pack["name"]]
    lines += ["%s=%.7f" % (key, pack[key]) for key in ("south", "west", "north", "east")]
    lines += ["zooms=%s" % zooms_text(pack["zooms"]), "squares=%d" % pack["squares"], "bytes=%d" % pack["bytes"],
              "source-date=%s" % pack["source-date"], "style=%s" % pack["style"], "credit=%s" % pack["credit"]]
    return "\n".join(lines) + "\n"


def plain(text, most):
    return 0 < len(text) <= most and all(32 <= ord(c) < 127 for c in text)


def a_date(text):
    parts = text.split("-")
    return (len(text) == 10 and len(parts) == 3 and all(p.isdigit() for p in parts) and len(parts[0]) == 4
            and 1 <= int(parts[1]) <= 12 and 1 <= int(parts[2]) <= 31)


def read_manifest(data):
    """The pack a manifest describes. Raises ValueError with what is wrong: the rules are the board's, and
    then what the board can do without (the counts, the date, the style and the credit) is asked for too."""
    if len(data) > MANIFEST_MOST:
        raise ValueError("pack.txt is over %d bytes" % MANIFEST_MOST)
    try:
        text = data.decode("ascii")
    except UnicodeDecodeError:
        raise ValueError("pack.txt is not plain ASCII")
    found, first = {}, None
    for line in text.split("\n"):
        line = line.rstrip("\r ")
        if not line or line.startswith("#"):
            continue
        key, equals, value = line.partition("=")                # As the board reads it: nothing is trimmed but the line's end.
        if not equals:
            raise ValueError("a line that is not key=value: %r" % line)
        if first is None:
            first = (key, value)
        found.setdefault(key, value)
    if not first or first[0] != "lookout-map-pack" or not first[1].isdigit():
        raise ValueError("the first line is not lookout-map-pack=%d" % FORMAT)
    if int(first[1]) != FORMAT:
        raise ValueError("format %s, and this reads format %d" % (first[1], FORMAT))
    missing = [key for key in KEYS if key not in found]
    if missing:
        raise ValueError("no %s" % ", ".join(missing))
    pack = {"name": found["name"], "source-date": found["source-date"], "style": found["style"], "credit": found["credit"]}
    if not plain(pack["name"], NAME_MOST):
        raise ValueError("the name is 1 to %d plain characters" % NAME_MOST)
    if not plain(pack["style"], STYLE_MOST):
        raise ValueError("the style is 1 to %d plain characters" % STYLE_MOST)
    if not plain(pack["credit"], CREDIT_MOST):
        raise ValueError("the credit is 1 to %d plain characters" % CREDIT_MOST)
    if not a_date(pack["source-date"]):
        raise ValueError("the source date is YYYY-MM-DD")
    try:
        for key in ("south", "west", "north", "east"):
            pack[key] = float(found[key])
        pack["squares"], pack["bytes"] = int(found["squares"]), int(found["bytes"])
    except ValueError:
        raise ValueError("a bound or a count that is not a number")
    if not (-FURTHEST <= pack["south"] < pack["north"] <= FURTHEST and -180 <= pack["west"] < pack["east"] <= 180):
        raise ValueError("the bounds are not a box on the map (south under north, west under east)")
    pack["zooms"] = zooms_of(found["zooms"])
    return pack


def box_of(pack):
    return pack["south"], pack["west"], pack["north"], pack["east"]


def expected(pack):
    """Every square the manifest says the pack has, as (zoom, column, row)."""
    for zoom in pack["zooms"]:
        c0, r0, c1, r1 = squares_of(box_of(pack), zoom)
        for column in range(c0, c1 + 1):
            for row in range(r0, r1 + 1):
                yield zoom, column, row


def folder_named(name):
    """Whether the board takes this as a pack's folder: not a zoom's number, short, and plain."""
    return (0 < len(name) <= FOLDER_MOST and not name.isdigit() and not name.startswith(".")
            and all(c.isalnum() or c in "-_" for c in name) and name.isascii())


def folder_for(name):
    slug = "".join(c.lower() if c.isascii() and c.isalnum() else "-" for c in name)
    while "--" in slug:
        slug = slug.replace("--", "-")
    slug = slug.strip("-")[:FOLDER_MOST].strip("-")
    return slug if slug and not slug.isdigit() else ("pack-" + slug)[:FOLDER_MOST]


# ---- What a folder or a zip holds: {(zoom, column, row): bytes}, and whatever else is in it by name.
def tree_of_folder(root):
    squares, other = {}, []
    for zoom in sorted(os.listdir(root)):
        path = os.path.join(root, zoom)
        if not (zoom.isdigit() and os.path.isdir(path)):
            continue
        if int(zoom) > DEEPEST:
            other.append(zoom + "/")
            continue
        for column in os.scandir(path):
            if not (column.name.isdigit() and column.is_dir()):
                other.append("%s/%s" % (zoom, column.name))
                continue
            for entry in os.scandir(column.path):
                row, end = os.path.splitext(entry.name)
                if end == ".565" and row.isdigit():
                    squares[(int(zoom), int(column.name), int(row))] = entry.stat().st_size
                elif not entry.name.startswith("."):
                    other.append("%s/%s/%s" % (zoom, column.name, entry.name))
    return squares, other


def trees_of_zip(path):
    """{top folder: (manifest bytes or None, squares, other)} for a zip of one pack or of several."""
    packs = {}
    with zipfile.ZipFile(path) as z:
        for info in z.infolist():
            parts = info.filename.split("/")
            if info.is_dir() or len(parts) < 2 or parts[0].startswith("__"):
                continue
            pack = packs.setdefault(parts[0], [None, {}, []])
            rest = parts[1:]
            if rest == [MANIFEST]:
                pack[0] = z.read(info) if info.file_size <= MANIFEST_MOST else b"x" * (MANIFEST_MOST + 1)
            elif len(rest) == 3 and rest[0].isdigit() and rest[1].isdigit() and rest[2].endswith(".565") and rest[2][:-4].isdigit():
                pack[1][(int(rest[0]), int(rest[1]), int(rest[2][:-4]))] = info.file_size
            elif rest != ["credit.txt"] and not rest[-1].startswith("."):
                pack[2].append("/".join(rest))
    return packs


# ---- Checking.
def some(items, most=8):
    items = sorted(items)
    return ", ".join("%d/%d/%d" % i if isinstance(i, tuple) else str(i) for i in items[:most]) + (" and %d more" % (len(items) - most) if len(items) > most else "")


def check_pack(folder, manifest, squares, other=()):
    """(pack or None, [what is wrong]) for one pack: its folder's name, its manifest's bytes, and its squares."""
    wrong = []
    if folder is not None and not folder_named(folder):
        wrong.append("the folder's name is not one the board takes (letters, digits, - and _, up to %d, not a number)" % FOLDER_MOST)
    if manifest is None:
        return None, wrong + ["no %s" % MANIFEST]
    try:
        pack = read_manifest(manifest)
    except ValueError as error:
        return None, wrong + [str(error)]
    want = set(expected(pack))
    missing = want - set(squares)
    extra = set(squares) - want
    sized = [key for key, size in squares.items() if size != SQUARE_BYTES]
    if missing:
        wrong.append("%d squares missing: %s" % (len(missing), some(missing)))
    if sized:
        wrong.append("%d squares not %d bytes: %s" % (len(sized), SQUARE_BYTES, some(sized)))
    if extra:
        wrong.append("%d squares the manifest does not say it has: %s" % (len(extra), some(extra)))
    if pack["squares"] != len(want):
        wrong.append("the manifest says %d squares, and its bounds and zooms come to %d" % (pack["squares"], len(want)))
    if pack["bytes"] != pack["squares"] * SQUARE_BYTES:
        wrong.append("the manifest says %d bytes, and its squares come to %d" % (pack["bytes"], pack["squares"] * SQUARE_BYTES))
    if other:
        wrong.append("%d things that are not squares: %s" % (len(other), some(other)))
    return pack, wrong


def credit_of(root):
    try:
        with open(os.path.join(root, "credit.txt")) as f:
            return f.readline().strip()[:CREDIT_MOST]
    except OSError:
        return ""


def read_bytes(path):
    try:
        with open(path, "rb") as f:
            return f.read(MANIFEST_MOST + 1)
    except OSError:
        return None


def look(path):
    """What is at `path`, as a list of (label, pack or None, squares, [what is wrong], note).

    A pack's folder gives one; a zip, each pack in it; a maps folder (or a folder that has one), each pack
    in it, and its own squares if it has any: under a pack.txt of its own, or with none as cards had before."""
    if os.path.isfile(path):
        if not zipfile.is_zipfile(path):
            return [(path, None, {}, ["neither a folder nor a zip"], "")]
        found = [(top, *check_pack(top, manifest, squares, other), squares) for top, (manifest, squares, other) in sorted(trees_of_zip(path).items())]
        return [(top, pack, squares, wrong, "") for top, pack, wrong, squares in found] or [(path, None, {}, ["a zip with no pack in it"], "")]
    if not os.path.isdir(path):
        return [(path, None, {}, ["no such folder"], "")]
    if not os.path.isfile(os.path.join(path, MANIFEST)) and os.path.isdir(os.path.join(path, "maps")):
        path = os.path.join(path, "maps")                     # A card's own folder: its maps.
    out = []
    squares, other = tree_of_folder(path)
    manifest = read_bytes(os.path.join(path, MANIFEST))
    packs = sorted(e.name for e in os.scandir(path) if e.is_dir() and not e.name.isdigit() and os.path.isfile(os.path.join(e.path, MANIFEST)))
    if manifest is not None:
        pack, wrong = check_pack(None if packs else os.path.basename(os.path.abspath(path)), manifest, squares, other)
        out.append((os.path.basename(os.path.abspath(path)) + "/", pack, squares, wrong, ""))
    elif squares:
        sized = [key for key, size in squares.items() if size != SQUARE_BYTES]
        wrong = ["%d squares not %d bytes: %s" % (len(sized), SQUARE_BYTES, some(sized))] if sized else []
        out.append(("(no manifest)", None, squares, wrong, "squares with no pack.txt, read as before packs: zooms %s, credit %s"
                    % (zooms_text({z for z, _, _ in squares}), credit_of(path) or "none")))
    for name in packs:
        inner, inner_other = tree_of_folder(os.path.join(path, name))
        pack, wrong = check_pack(name, read_bytes(os.path.join(path, name, MANIFEST)), inner, inner_other)
        out.append((name, pack, inner, wrong, ""))
    for entry in sorted(os.scandir(path), key=lambda e: e.name):
        if entry.is_dir() and not entry.name.isdigit() and not entry.name.startswith(".") and entry.name not in packs:
            out.append((entry.name, None, {}, [], "a folder with no pack.txt: the board passes it by"))
    if len(packs) + (manifest is not None) > PACKS_MOST:
        out.append(("(too many)", None, {}, ["%d packs, and the board reads %d" % (len(packs) + (manifest is not None), PACKS_MOST)], ""))
    return out or [(path, None, {}, ["no pack and no squares"], "")]


def size_text(count):
    return "%.2f GB" % (count / 1e9) if count >= 1e9 else "%.1f MB" % (count / 1e6)


def line_of(label, pack, squares, note):
    if pack is None:
        return "%-24s %s" % (label, note or "not a pack") + (" (%d squares, %s)" % (len(squares), size_text(sum(squares.values()))) if squares else "")
    return ("%-24s %-24s zooms %-8s %7d squares %10s  data %s  %s  %s\n%-24s south %.4f west %.4f north %.4f east %.4f"
            % (label, pack["name"], zooms_text(pack["zooms"]), pack["squares"], size_text(pack["bytes"]), pack["source-date"], pack["style"],
               pack["credit"], "", pack["south"], pack["west"], pack["north"], pack["east"]))


# ---- Making.
def bounds_from(squares):
    """The box the squares there are fill at their deepest zoom, half a pixel inside its edge, so that it
    touches those squares and no others."""
    zoom = max(z for z, _, _ in squares)
    columns = [c for z, c, _ in squares if z == zoom]
    rows = [r for z, _, r in squares if z == zoom]
    north, west = place(min(columns) * SIDE + 0.5, min(rows) * SIDE + 0.5, zoom)
    south, east = place((max(columns) + 1) * SIDE - 0.5, (max(rows) + 1) * SIDE - 0.5, zoom)
    return south, west, north, east


def make(folder, name, source_date, box=None, style=None, credit=None):
    """Writes FOLDER/pack.txt for the squares FOLDER holds. Returns (pack, [what is wrong])."""
    squares, other = tree_of_folder(folder)
    if not squares:
        raise ValueError("no squares in %s" % folder)
    credit = (credit or credit_of(folder)).strip()
    if not credit:
        raise ValueError("no credit: give --credit, or a credit.txt beside the squares")
    box = tuple(box) if box else bounds_from(squares)
    pack = {"name": name.strip(), "south": box[0], "west": box[1], "north": box[2], "east": box[3], "zooms": sorted({z for z, _, _ in squares}),
            "source-date": source_date, "style": (style or "UNKNOWN").strip(), "credit": credit}
    pack["squares"] = sum(1 for _ in expected(pack))
    pack["bytes"] = pack["squares"] * SQUARE_BYTES
    text = manifest_text(pack).encode("ascii", "replace")
    read_manifest(text)                                       # Refused here, before anything is written.
    with open(os.path.join(folder, MANIFEST), "wb") as f:
        f.write(text)
    return check_pack(None, text, squares, other)


def zip_pack(folder, pack, target=None):
    """The pack as a zip that unpacks to one folder, named for the pack. Returns the zip's path."""
    top = folder_for(pack["name"])
    target = target or os.path.join(os.path.dirname(os.path.abspath(folder)), top + ".zip")
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        z.write(os.path.join(folder, MANIFEST), "%s/%s" % (top, MANIFEST))
        for zoom, column, row in sorted(expected(pack)):
            z.write(os.path.join(folder, str(zoom), str(column), "%d.565" % row), "%s/%d/%d/%d.565" % (top, zoom, column, row))
    return target


def main(argv):
    if not argv:
        sys.exit(__doc__)
    what, rest = argv[0].lstrip("-"), argv[1:]
    if what == "make":
        try:
            folder = rest[0]
            name = rest[rest.index("--name") + 1]
            date = rest[rest.index("--source-date") + 1]
            box = tuple(float(v) for v in rest[rest.index("--box") + 1:rest.index("--box") + 5]) if "--box" in rest else None
            style = rest[rest.index("--style") + 1] if "--style" in rest else None
            credit = rest[rest.index("--credit") + 1] if "--credit" in rest else None
            if not os.path.isdir(folder) or (box is not None and len(box) != 4):
                raise ValueError
        except (IndexError, ValueError):
            sys.exit(__doc__)
        try:
            pack, wrong = make(folder, name, date, box, style, credit)
        except ValueError as error:
            print("not made: %s" % error)
            return 1
        print("%s: %d squares, %s, zooms %s" % (pack["name"], pack["squares"], size_text(pack["bytes"]), zooms_text(pack["zooms"])))
        for line in wrong:
            print("  wrong: %s" % line)
        if wrong:
            return 1
        base = os.path.basename(os.path.abspath(folder))
        if not folder_named(base):
            print("the folder's name is not one the board takes: put it on the card as maps/%s" % folder_for(pack["name"]))
        if "--zip" in rest:
            print("zip: %s" % zip_pack(folder, pack))
        return 0
    if what in ("check", "list") and rest:
        bad = 0
        for path in rest:
            for label, pack, squares, wrong, note in look(path):
                print(line_of(label, pack, squares, note))
                if what == "check":
                    for line in wrong:
                        print("  wrong: %s" % line)
                    if pack is not None and not wrong:
                        print("  whole: every square its manifest says, each %d bytes" % SQUARE_BYTES)
                    bad += len(wrong)
        return 1 if bad else 0
    sys.exit(__doc__)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
