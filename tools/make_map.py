#!/usr/bin/env python3
"""A map for both handhelds, the 3.5" and the 4.3", in one command: drawn, put in one file, checked, and copied to the card.

    make_map.py EXTRACT.osm.pbf "NAME" --box SOUTH WEST NORTH EAST [--zooms 11-16] [--card CARD]
                [--source-date YYYY-MM-DD] [--out FOLDER]

EXTRACT is an OpenStreetMap extract in its PBF form, as regional download sites give it; NAME is
the map's, up to 24 characters; the box is four numbers in degrees. The map is written as
FOLDER/<name>.map, or in this folder. With --card, the card's own folder as the computer shows it,
it is also copied there as maps/<name>.map and read back from the card, byte for byte.

A map already there under that name is replaced only once the new one is whole beside it. Nothing
else on the card is touched, and nothing is fetched. The squares drawn on the way are kept in a
folder of their own beside the map and removed at the end: they take some thirty times its room.

It needs what tools/render_squares.py needs. The map's form is in tools/map_pack.py.
"""
import os
import shutil
import sys
import tempfile
import time

import map_pack

CHUNK = 1 << 20


def uncached(f):
    """Asks that `f` be read from the card itself and not from the computer's memory of what was written."""
    try:
        import fcntl
        if hasattr(fcntl, "F_NOCACHE"):
            fcntl.fcntl(f.fileno(), fcntl.F_NOCACHE, 1)
        elif hasattr(os, "posix_fadvise"):
            os.posix_fadvise(f.fileno(), 0, 0, os.POSIX_FADV_DONTNEED)
    except (ImportError, OSError):
        pass


def same(one, other):
    if os.path.getsize(one) != os.path.getsize(other):
        return False
    with open(one, "rb") as a, open(other, "rb", buffering=0) as b:
        uncached(b)
        while True:
            want = a.read(CHUNK)
            have = b""
            while len(have) < len(want):
                more = b.read(len(want) - len(have))
                if not more:
                    return False
                have += more
            if want != have:
                return False
            if not want:
                return True


def copied(path, target):
    """Copies the file beside `target`, reads it back, and only then gives it its name. Returns where it is."""
    beside = target + ".part"
    try:
        with open(path, "rb") as a, open(beside, "wb") as b:
            shutil.copyfileobj(a, b, CHUNK)
            b.flush()
            os.fsync(b.fileno())
        if not same(path, beside):
            raise ValueError("the card did not give back what was written to it: try another card")
        os.replace(beside, target)
    finally:
        if os.path.exists(beside):
            os.remove(beside)
    return target


def held(maps, name):
    """The maps a board counts in that folder, files and folders from before them, but for the one called `name`."""
    return [e.name for e in os.scandir(maps) if e.name != name and not e.name.startswith(".")
            and (e.name.endswith(".map") or os.path.isfile(os.path.join(e.path, map_pack.MANIFEST)))]


def to_card(path, card):
    """Copies the map to the card's maps folder and reads it back. Returns where it is."""
    if not os.path.isdir(card):
        raise ValueError("no card at %s" % card)
    maps = os.path.join(card, "maps")
    target = os.path.join(maps, os.path.basename(path))
    size = os.path.getsize(path)
    if shutil.disk_usage(card).free < size + CHUNK:
        raise ValueError("the card has no room for %s" % map_pack.size_text(size))
    os.makedirs(maps, exist_ok=True)
    others = held(maps, os.path.basename(path))
    if len(others) >= map_pack.PACKS_MOST:
        raise ValueError("the card has %d maps, and the board reads %d: take one off first" % (len(others), map_pack.PACKS_MOST))
    return copied(path, target)


def option(argv, name, count=1):
    if name not in argv:
        return None
    at = argv.index(name)
    values = argv[at + 1:at + 1 + count]
    if len(values) != count:
        raise ValueError
    del argv[at:at + 1 + count]
    return values


def main(argv, draw=None):
    argv = list(argv)
    try:
        box = option(argv, "--box", 4)
        zooms = option(argv, "--zooms") or ["11-16"]
        card, dated, out = (option(argv, name) for name in ("--card", "--source-date", "--out"))
        extract, name = argv
        if not box or not map_pack.plain(name.strip(), map_pack.NAME_MOST):
            raise ValueError
    except ValueError:
        sys.exit(__doc__)
    if card and not os.path.isdir(card[0]):                   # Said now, not after minutes of drawing.
        print("no card at %s" % card[0])
        return 1
    if draw is None:
        import render_squares
        draw = render_squares.main
    out, base = out[0] if out else ".", map_pack.folder_for(name)
    began = time.time()
    os.makedirs(out, exist_ok=True)
    work = tempfile.mkdtemp(prefix="drawing-", dir=out)
    try:
        folder = os.path.join(work, base)
        more = ["--source-date", dated[0]] if dated else []
        if draw([extract, folder, "--box", *box, "--zooms", zooms[0], "--pack", name.strip(), *more]):
            return 1
        path, pack, size = map_pack.pack_file(folder, os.path.join(out, base + ".map"))
        print("%s: %s, %d squares in %s, read back whole" % (path, pack["name"], pack["squares"], map_pack.size_text(size)))
        if card:
            print("on the card, and the same read back: %s" % to_card(path, card[0]))
            print("eject the card, put it in the board, and restart the board")
    except (ValueError, OSError) as error:
        print("not made: %s" % error)
        return 1
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print("%d seconds" % (time.time() - began))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
