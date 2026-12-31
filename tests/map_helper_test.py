"""tools/map_helper.py: a made-up state file, a made-up card, and every question answered. Places within two degrees of nought."""
import builtins
import errno
import io
import os
import random
import shutil
import signal
import sys
import tempfile
from contextlib import redirect_stdout

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))
sys.path.insert(0, os.path.dirname(__file__))
import map_helper as tool


def lines_to_paste():
    """What is said where something is missing: exact lines, and nothing is run."""
    kept, platform, root = tool.importlib.import_module, sys.platform, tool.ROOT

    def none(name):
        raise ImportError(name)
    with tempfile.TemporaryDirectory() as work:
        try:
            tool.importlib.import_module, tool.ROOT = none, os.path.join(work, "a folder")
            for name, line in (("darwin", "    brew install cairo pkg-config\n"), ("linux", "    sudo apt install python3-venv python3-dev gcc libcairo2-dev pkg-config\n")):
                sys.platform = name
                code, said = run()
                assert code == 1 and line in said and "    python3 -m pip install numpy pycairo\n" in said and "    cd '" in said and "numpy and pycairo" in said, said
            os.makedirs(os.path.join(tool.ROOT, "build", "map-tools", "bin"))
            open(os.path.join(tool.ROOT, "build", "map-tools", "bin", "activate"), "w").close()
            code, said = run()                                # Set up already, in another window: one line does.
            assert "    . build/map-tools/bin/activate\n" in said and "apt" not in said, said
            sys.platform = "win32"
            code, said = run()
            assert code == 1 and "do not run on Windows" in said
        finally:
            tool.importlib.import_module, sys.platform, tool.ROOT = kept, platform, root
    version, tool.PYTHON = tool.PYTHON, (9, 1)
    code, said = run()
    tool.PYTHON = version
    assert code == 1 and "needs Python 9.1 or newer" in said


def run(*argv, answers=(), spots="none"):
    """The helper's code and words, with `answers` typed; one that is an error is raised in its place. Beside other options,
    `spots` is the answer about a list of one's own, or None to be asked."""
    said, left = io.StringIO(), list(answers)
    argv += ("--spots", spots) if argv and spots else ()

    def typed(question):
        print(question, end="")
        if not left:
            raise EOFError
        answer = left.pop(0)
        if isinstance(answer, BaseException):
            raise answer
        print(answer)
        return answer
    kept, builtins.input = builtins.input, typed
    try:
        with redirect_stdout(said):
            code = tool.main(argv)
    finally:
        builtins.input = kept
    assert not left, ("never asked for", left, said.getvalue())
    assert "Traceback" not in said.getvalue()
    return code, said.getvalue()


lines_to_paste()
try:
    import cairo  # noqa: F401
    import numpy  # noqa: F401
except ImportError:
    print("map helper: the lines to paste; no numpy or pycairo here, so the rest was not tried")
    sys.exit(0)
import make_cameras
import make_map
import map_pack
from render_squares_test import blob, deltas, field, varint

READER = {"man_made": "surveillance", "surveillance:type": "ALPR"}


def state(path, blocks, dated=True, says=b""):
    """A file of blocks, `says` more of its head, each ("n", [(id, north, east, tags)]), ("w", [(id, tags, node ids)]) or ("r", [(id, tags, way ids)])."""
    out = blob(b"OSMHeader", says + field(4, b"OsmSchema-V0.6") + (field(32, 1797746400) if dated else b""))
    for kind, items in blocks:
        strings = [b""]

        def text(s):
            s = s.encode()
            if s not in strings:
                strings.append(s)
            return strings.index(s)

        def words(tags):
            return field(2, b"".join(varint(text(k)) for k in tags)) + field(3, b"".join(varint(text(v)) for v in tags.values()))
        if kind == "n":
            tags = b"".join(b"".join(varint(text(k)) + varint(text(v)) for k, v in n[3].items()) + b"\0" for n in items)
            group = field(2, field(1, deltas([n[0] for n in items])) + field(8, deltas([round(n[1] * 1e7) for n in items]))
                          + field(9, deltas([round(n[2] * 1e7) for n in items])) + field(10, tags))
        elif kind == "w":
            group = b"".join(field(3, field(1, n) + words(tags) + field(8, deltas(refs))) for n, tags, refs in items)
        else:
            group = b"".join(field(4, field(1, n) + words(tags) + field(8, b"\0" * len(ways)) + field(9, deltas(ways)) + field(10, b"\1" * len(ways)))
                             for n, tags, ways in items)
        out += blob(b"OSMData", field(1, b"".join(field(1, s) for s in strings)) + field(2, group))
    with open(path, "wb") as f:
        f.write(out)
    return path


def border(name, **more):
    return {"boundary": "administrative", "name": name, **more}


BLOCKS = [
    ("n", [(1, 0.50, 0.50, {"place": "town", "name": "\u00c9lan-Made Up"}), (2, 0.51, 0.51, dict(READER, direction="90")), (3, 0.495, 0.5, READER),
           (4, 1.4, 1.4, {"place": "city", "name": "Bigmade"}), (5, 1.4, 1.5, READER), (6, 0.9, 0.9, {"note": "place"})]),
    ("n", [(10, 0.48, 0.47, {}), (11, 0.48, 0.53, {}), (12, 0.52, 0.53, {}), (13, 0.52, 0.47, {}),
           (14, 1.0, 1.4, {"place": "village", "name": "Twin Fork", "is_in:county": "Madeup"}), (15, 1.4, 1.0, {"place": "village", "name": "Twin Fork"}),
           (16, 0.0, 0.0, {"place": "city", "name": "St. Wide"})]),
    ("n", [(20, -1.5, -1.5, {}), (21, 1.5, 1.5, {}), (22, -1.5, 1.5, {})]),
    ("w", [(30, {}, [10, 11, 12]), (31, {}, [12, 13, 10]), (32, {"highway": "primary"}, [10, 12])]),
    ("w", [(40, {}, [20, 21, 22, 20])]),
    ("r", [(50, border("\u00c9lan-Made Up", admin_level="8"), [30, 31]), (51, border("Saint Wide"), [40]), (52, {"type": "route", "name": "Bigmade"}, [40])]),
]


def grid(first, *boxes):
    """Points a hundredth of a degree apart over (south, west, north, east) boxes, in hundredths."""
    at = [(n / 100, e / 100) for south, west, north, east in boxes for n in range(south, north + 1) for e in range(west, east + 1)]
    return ("n", [(first + i, north, east, {}) for i, (north, east) in enumerate(at)])


def mended(work, card, here, file, go, kept):
    """What a second reader found wrong, each as it was found."""
    maps, out = os.path.join(card, "maps"), os.path.join(work, "out")

    # The map stops where the data does, whatever rectangle the file's head gives: said before the yes, and more strongly where it is reached.
    rectangle = field(1, b"".join(bytes([n << 3]) + varint(v * 2) for n, v in ((1, 0), (2, 2 * 10 ** 9), (3, 2 * 10 ** 9), (4, 0))))
    town = ("n", [(1, 0.5, 0.5, {"place": "town", "name": "Lineville"}), (2, 0.2, 0.5, {"place": "hamlet", "name": "Midmade"})])
    edged = state(os.path.join(work, "edged.osm.pbf"), [town, grid(100, (-20, 0, 50, 100), (50, 130, 150, 200))], says=rectangle)
    plain, strong = "The map stops where your file stops: past the state line it is blank", "YOUR FILE HAS NOTHING IN ABOUT "
    code, said = run("--file", edged, "--town", "lineville", "--around", "ten", "--card", "none", "--out", out, answers=["no"])
    before = said.partition("Start?")[0]
    assert code == 0 and strong in before and plain in before, said
    assert 40 <= int(before.partition(strong)[2].partition("%")[0]) <= 50, before     # The line runs through its middle; a row of points stands on it.
    code, said = run("--file", edged, "--town", "midmade", "--around", "town", "--card", "none", "--out", out, answers=["no"])
    assert code == 0 and plain[1:] in said.partition("Start?")[0] and strong not in said and "only part of the border" not in said, said
    part = state(os.path.join(work, "part.osm.pbf"), BLOCKS[:5] + [("r", [(50, border("Edgetown"), [30, 99])])])
    code, said = run("--file", part, "--town", "edgetown", "--around", "town", "--card", "none", "--out", out, answers=["no"])
    assert code == 0 and "only part of the border of Edgetown is in your file" in said.partition("Start?")[0], said

    # A border goes to the biggest place of its name inside it, whichever comes first in the file; or to the one of its own kind.
    marks = [{"place": "neighbourhood", "name": "Samename"}, {"place": "city", "name": "Samename"}]
    for tags in (marks, marks[::-1]):
        path = state(os.path.join(work, "same.osm.pbf"), [("n", [(1 + i, 0.4 + i / 10, 0.5, t) for i, t in enumerate(tags)]), BLOCKS[2], BLOCKS[4], ("r", [(50, border("Samename"), [40])])])
        with redirect_stdout(io.StringIO()):
            found = tool.StateFile(path, tool.walk(path)).towns("samename")
        assert [(p.kind, round(p.box[2] - p.box[0], 2)) for p in found] == [("city", 3.0), ("neighbourhood", 0.03)], [(p.kind, p.box) for p in found]
    path = state(os.path.join(work, "nested.osm.pbf"), [("n", [(1, 0.5, 0.5, {"place": "town", "name": "Nested"}), (2, 0.5, 0.501, {"place": "village", "name": "Nested"})])] + BLOCKS[1:5]
                 + [("r", [(50, border("Nested", border_type="village"), [30, 31]), (51, border("Nested", border_type="town"), [40])])])
    with redirect_stdout(io.StringIO()):
        found = tool.StateFile(path, tool.walk(path)).towns("nested")
    assert [(p.kind, round(p.box[2] - p.box[0], 2)) for p in found] == [("town", 3.0), ("village", 0.04)], [(p.kind, p.box) for p in found]

    # One border inside the other, both of the same name: the level tells whose is whose, or else the bigger goes to the bigger place.
    # A county of a lone town's name is not taken for it, and a border that is only the quarter's is not the city's.
    def sizes(kinds, *levels):
        path = os.path.join(work, "both.osm.pbf")
        near = [(1 + i, 0.5, 0.5 + i / 1000, {"place": k, "name": "Samename"}) for i, k in enumerate(kinds)]
        rings = [(50 + i, border("Samename", **({"admin_level": level} if level else {})), ways) for i, (level, ways) in enumerate(levels)]
        state(path, [("n", near)] + BLOCKS[1:5] + [("r", rings)])
        with redirect_stdout(io.StringIO()):
            return {p.kind: round(p.box[2] - p.box[0], 2) for p in tool.StateFile(path, tool.walk(path)).towns("samename") if p.kind}
    small, large = [30, 31], [40]
    for flip in (1, -1):
        assert sizes(("city", "quarter")[::flip], *(("10", small), ("8", large))[::flip]) == {"city": 3.0, "quarter": 0.04}
        assert sizes(("city", "quarter")[::flip], *((None, small), (None, large))[::flip]) == {"city": 3.0, "quarter": 0.04}
        assert sizes(("town", "village")[::flip], *(("8", small), ("8", large))[::flip]) == {"town": 3.0, "village": 0.04}
        assert sizes(("city", "quarter")[::flip], *(("8", small), ("6", large))[::flip])["city"] == 0.04
        assert sizes(("town",), *(("8", small), ("6", large))[::flip]) == {"town": 0.04}
        assert sizes(("town",), *((None, small), (None, large))[::flip]) == {"town": 0.04}
        only = sizes(("city", "quarter")[::flip], ("10", small))
        assert only["quarter"] == 0.04 and only["city"] > 0.2, only

    # A full card is called full, not locked; and its room is not rounded up to something.
    def full(path, mode="r", *more):
        if str(path).endswith("lookout-trial.part"):
            raise OSError(errno.ENOSPC, "No space left on device")
        return open(path, mode, *more)
    tool.open = full
    code, said = run(*go)
    del tool.open
    assert code == 1 and "That card is full. Make room on it" in said and "LOCK" not in said, said
    assert [tool.size_of(n) for n in (0, 4096, 10 ** 6, 2 * 10 ** 9)] == ["0 MB", "under 1 MB", "1 MB", "2.0 GB"]
    kept()

    # Stopped by a closed window or by Ctrl-C pressed over and over, it clears up first; what a killed run left goes at the next.
    packed, same, rmtree, handlers = map_pack.pack_file, make_map.same, shutil.rmtree, [signal.getsignal(n) for n in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP)]

    def struck(number):
        def strike(*_):
            os.kill(os.getpid(), number)
            assert False, "not stopped"
        return strike

    def again(*a, **k):
        os.kill(os.getpid(), signal.SIGINT)
        return rmtree(*a, **k)

    def nothing_left():
        kept()
        assert not [n for n in os.listdir(out) if "drawing" in n], os.listdir(out)
    for number in (signal.SIGHUP, signal.SIGTERM, signal.SIGINT):
        map_pack.pack_file, shutil.rmtree = struck(number), again
        code, said = run(*go)
        map_pack.pack_file, shutil.rmtree = packed, rmtree
        assert code == 130 and "Stopping, and clearing up." in said and "Stopped. Nothing was left half made" in said, said
        nothing_left()
    make_map.same = struck(signal.SIGHUP)                     # In the middle of the copy.
    code, said = run(*go)
    make_map.same = same
    assert code == 130 and "Stopped." in said, said
    nothing_left()
    assert handlers == [signal.getsignal(n) for n in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP)]
    child = os.fork()
    if not child:
        os._exit(0)
    os.waitpid(child, 0)
    dead, live = "lookout-drawing-%d" % child, "lookout-drawing-%d" % os.getppid()
    folders = {name: os.path.join(out, name) for name in (dead, live, "drawing-holidays")}
    for folder in folders.values():
        os.makedirs(os.path.join(folder, "drawing-made-up"))
        open(os.path.join(folder, "my sketches.txt"), "w").close()
    asked_for = ("--file", edged, "--town", "midmade", "--around", "town", "--card", "none", "--cameras", "keep", "--out", out)
    ours = []

    def watched(*more, **named):
        ours.append(os.path.isfile(os.path.join(out, tool.WORK + str(os.getpid()), tool.OURS)))
        return packed(*more, **named)
    map_pack.pack_file = watched                              # A run's own folder can be known again, were the run cut off here.
    code, said = run(*asked_for, answers=["yes"])             # A person's own folder, whatever it is called: this helper's file is not in it.
    assert code == 0 and all(os.path.isfile(os.path.join(f, "my sketches.txt")) for f in folders.values()) and "Clearing up what" not in said, said
    map_pack.pack_file = packed
    assert ours == [True], ours
    for name in (dead, live):
        open(os.path.join(folders[name], tool.OURS), "w").close()
    code, said = run(*asked_for, answers=["no"])              # Nothing is cleared before the yes.
    assert code == 0 and os.path.isdir(folders[dead]) and "Clearing up what" not in said and "nothing was changed" in said, said
    code, said = run(*asked_for, answers=["yes"])
    assert code == 0 and not os.path.exists(folders[dead]) and os.path.isdir(folders[live]) and "Clearing up what a run that was cut off left" in said, said
    rmtree(folders[live])
    rmtree(folders["drawing-holidays"])
    for name in ("MIDMADE.map", "cameras.cam"):               # What the two whole runs made.
        if os.path.exists(os.path.join(out, name)):
            os.remove(os.path.join(out, name))

    # Maps held as folders, from before a map was one file, count too: said before the drawing.
    for i in range(map_pack.PACKS_MOST):
        os.makedirs(os.path.join(maps, "old-%d" % i))
        open(os.path.join(maps, "old-%d" % i, "pack.txt"), "w").close()
    code, said = run(*go)
    assert code == 1 and "The card has 16 maps" in said and "Drawing" not in said, said
    for i in range(map_pack.PACKS_MOST):
        rmtree(os.path.join(maps, "old-%d" % i))
    kept()

    # Plate readers mapped as ways are left out by the camera tool: how many is said, and nothing is promised of every one.
    ways = state(os.path.join(work, "ways.osm.pbf"), [("n", [(1, 0.5, 0.5, {"place": "town", "name": "Waymade"}), (2, 0.5, 0.51, {})]), ("w", [(3, READER, [1, 2])])])
    code, said = run("--file", ways, "--town", "waymade", "--around", "town", "--card", "none", "--out", out, "--yes")
    assert code == 0 and "every plate reader" not in said and "No plate reader or police or city camera is marked as a point in all of WAYS" in said and "Left out: 1 mapped as an outline" in said, said
    os.remove(os.path.join(out, "waymade.map"))

    # A plain file where the maps folder goes is said before the drawing; a card that is still in is not called pulled out.
    os.rename(maps, maps + "-aside")
    open(maps, "w").close()
    code, said = run(*go)
    os.remove(maps)
    os.rename(maps + "-aside", maps)
    assert code == 1 and "The card has a file named maps" in said and "Drawing" not in said, said
    copied = make_map.copied

    def refused(*_):
        raise OSError(errno.EIO, "Input/output error")
    make_map.copied = refused
    code, said = run(*go)
    make_map.copied = copied
    assert code == 1 and "The card would not take it (input/output error)" in said and "pulled out" not in said, said
    kept()

    # A damaged file is called one, whatever byte of it is wrong: here first a size that reads as bytes, then bytes at random.
    with open(file, "rb") as f:
        whole = f.read()
    at = whole.index(b"OSMData") + 7
    assert whole[at] == 3 << 3
    chance = random.Random(1)
    path = os.path.join(work, "bent.osm.pbf")
    for i in range(400):
        bent = bytearray(whole)
        if i:
            for _ in range(chance.randint(1, 3)):
                bent[chance.randrange(len(bent))] = chance.randrange(256)
        else:
            bent[at] = 3 << 3 | 2
        with open(path, "wb") as f:
            f.write(bent)
        code, said = run("--file", path, "--town", "Bigmade", "--around", "town", "--card", "none", "--out", out, "--which", "1")
        assert "does not know" not in said and (i or "That file is not whole" in said), (i, said)
    bent = bytearray(whole)                                   # And packed data that reads as a number, in the first block of data.
    at = whole.index(b"\x1a", at + 6)
    bent[at] = 3 << 3
    with open(path, "wb") as f:
        f.write(bent)
    code, said = run("--file", path, "--town", "Bigmade")
    assert code == 1 and "That file is damaged inside" in said, said

    # The kind of a border is cleaned as its name is.
    hostile = [("n", [(1, 0.5, 0.5, {"place": "town", "name": "Twice"})])] + BLOCKS[2:5] + [("r", [(50, border("Twice", border_type="a\x1b[2Jb"), [40]), (51, border("Twice", border_type="c\x1b[2Jd"), [40])])]
    code, said = run("--file", state(os.path.join(work, "kinds.osm.pbf"), hostile), "--town", "twice", answers=[EOFError()])
    assert code == 1 and "There are 2 of that name" in said and "\x1b" not in said and "?[2J" in said, said


def own_list(work, here, file, none):
    """A list of the person's own: asked for each time, looked at before anything is made, and on the card only after the yes."""
    card, out, own = (os.path.join(work, n) for n in ("SPARE", "listed", "my list.txt"))
    maps, asks = os.path.join(card, "maps"), "A LIST OF YOUR OWN?"
    os.makedirs(card)
    here[card] = ["msdos", True]
    plan = ("--file", file, "--town", "\u00e9lan made up", "--around", "town", "--card", card, "--out", out)

    def on_card():
        with open(os.path.join(maps, "cameras.cam"), "rb") as f:
            data = f.read()
        return data, [kind for _, _, kind in make_cameras.marks(data)].count(make_cameras.UNCONFIRMED)

    def put(name, data):
        with open(os.path.join(work, name), "wb") as f:
            f.write(data)
        return os.path.join(work, name)
    put("my list.txt", b"latitude,longitude,note\r\n0.507,0.498,by the library\r\n0.501,0.502,a corner\r\n0.5101,0.51,at a reader\r\n1.2,1.2,elsewhere\r\n")

    # No is no, and is all that most people ever say to it.
    code, said = run(*plan, spots=None, answers=["no", "yes"])
    as_was = on_card()[0]
    assert code == 0 and asks in said and "Drag your list" not in said and "  List:" not in said and "your own list" not in said, said

    # One that will not do is told in plain words, and asked for again; the card is not touched before the yes.
    bad = ["", os.path.join(work, "gone.txt"), put("rich.txt", b"{\\rtf1\\ansi\n0.5,0.5}"), put("sheet.csv", b"PK\3\4\0\0"), put("wide.txt", "0.5,0.5".encode("utf-16")),
           put("words.txt", b"0.5,0.5\nby the library\n"), put("far.txt", b"0.5,0.5\n99,0.5\n"), put("empty.txt", b""), put("many.txt", b"0.5,0.5\n" * 5001),
           put("first.txt", b"(0.501, 0.502)\n0.507,0.498,by the library\n")]
    code, said = run(*plan, spots=None, answers=["what", "yes", *bad, own.replace(" ", "\\ ") + " ", "no"])
    assert code == 0 and "Type yes or no." in said and said.count("There is no file there.") == 2 and said.count("not plain text. In TextEdit choose Format, Make Plain Text") == 3, said
    for why in ("line 2 of the list is not a latitude, a comma and a longitude", "line 2 of the list is not a place on the map", "the list has no place in it", "the list has more than 5000",
                "line 1 of the list has a number in it but is not a latitude, a comma and a longitude. If it is a heading, take it out"):
        assert "That list cannot be used: %s" % why in said, (why, said)
    assert said.count("one place, latitude first, such as 0.501,0.502") == 5 and "library" not in said, said
    assert "  List:    my list.txt, 4 places, 3 of them on this map\n" in said.partition("Start?")[0] and "nothing was changed" in said, said
    assert on_card() == (as_was, 0)
    code, said = run(*plan, spots=None, answers=["yes", bad[2], "no", "no"])      # And one that cannot be mended is gone on without.
    assert code == 0 and "Start?" in said and "  List:" not in said, said
    code, said = run(*plan, "--yes", spots=bad[5])
    assert code == 1 and "line 2 of the list" in said and on_card() == (as_was, 0), said

    # After the yes: marked, counted apart from the cameras, and one at a mapped camera is left out.
    code, said = run(*plan, spots=None, answers=["yes", own, "yes"])
    assert code == 0 and "On your map: 2 plate readers and 2 places of your list." in said and "Your list: 3 places added, 1 left out: at a mapped camera" in said, said
    assert "In all of MADE UP LAND: 3 plate readers." in said and on_card()[1] == 3 and sorted(os.listdir(card) + os.listdir(maps)) == ["cameras.cam", "elan-made-up.map", "maps"], said
    with_list = on_card()[0]

    # The next run says it is there, and asks for it again: a yes keeps it, and a no says before the start what is lost.
    has = "The camera file there now has 3 places of your own list."
    code, said = run(*plan, spots=None, answers=["no", "no"])
    assert code == 0 and has + " To keep them, type yes" in said and has + " The new one will not." in said.partition("Start?")[0].partition("WHAT I WILL DO")[2], said
    assert on_card()[0] == with_list
    code, said = run(*plan, spots=None, answers=["yes", "'%s'" % own, "yes"])
    assert code == 0 and has in said and "The new one will not" not in said and on_card() == (with_list, 3), said

    # Another state's file: kept, it keeps its list, and nothing is asked. None mapped: the list has no file to go into, and that is said.
    bare = ("--file", none, "--town", "bare", "--around", "town", "--card", card, "--out", out)
    code, said = run(*bare, "--cameras", "keep", spots=None, answers=["no"])
    assert code == 0 and asks not in said and has not in said, said
    for more in (bare + ("--cameras", "replace"), bare[:-3] + ("none", "--out", out)):
        code, said = run(*more, answers=["no"])
        assert code == 0 and has + " The new one will not." in said.partition("Start?")[0], said
    code, said = run(*bare[:-3], "none", "--out", os.path.join(work, "bare"), "--yes", spots=own)
    assert code == 0 and "So your list was not added either" in said, said
    code, said = run("--file", file, "--town", "bigmade", "--around", "town", "--card", card, "--out", out, spots=own, answers=["no"])
    assert code == 0 and "  List:    my list.txt, 4 places, none of them on this map\n" in said, said

    # The state's name as a person writes it, in a file made by hand, is the same state's.
    with redirect_stdout(io.StringIO()):
        assert make_cameras.main(["Made Up Land", file, "--out", out, "--card", card]) == 0
    code, said = run(*plan, answers=["no"])
    assert code == 0 and "A card holds one" not in said and "The camera file on the card is replaced" in said, said
    here.pop(card)


def main():
    with tempfile.TemporaryDirectory() as work:
        work = os.path.realpath(work)
        card, wrong_card, home, out = (os.path.join(work, n) for n in ("NO NAME", "EXFAT", "home", "out"))
        downloads = os.path.join(home, "Downloads")
        for folder in (card, wrong_card, downloads):
            os.makedirs(folder)
        here = {card: ["msdos", True], wrong_card: ["exfat", True]}
        tool.mounts = lambda: [("/", "apfs", True), ("/elsewhere/CARD", "msdos", True)] + [(k, *v) for k, v in here.items() if os.path.isdir(k)]
        tool.card_roots, tool.own_disk, os.environ["HOME"] = (lambda: [work]), (lambda folder: folder == "/"), home
        tool.ROOT = work
        os.chdir(work)
        code, said = run(answers=[""])
        assert code == 1 and "no .osm.pbf file in your Downloads" in said and "drag the file" in said and "no answer" in said, said

        file = state(os.path.join(downloads, "made-up-land-latest.osm.pbf"), BLOCKS)
        open(os.path.join(downloads, "other.osm.pbf.crdownload"), "w").close()
        keys = os.path.join(card, "lookout_upload.cfg")
        with open(keys, "w") as f:
            f.write("made up")
        os.utime(keys, (1, 1))
        os.chmod(keys, 0)                                     # Opening it would fail, and be seen.
        maps = os.path.join(card, "maps")
        map_name = "elan-made-up.map"

        # All of it by its questions: capitals, accents and hyphens do not matter, a slip is asked again.
        code, said = run(answers=["7", "1", "nowhere at all", "elan made", "1", "3", "1", "9", "2", "1", "no", "maybe", "yes"])
        assert code == 0 and "1. made-up-land-latest.osm.pbf" in said and "other.osm.pbf.crdownload is still downloading" in said, said
        assert "There is no nowhere at all in this file" in said and "Did you mean" in said and "EXFAT cannot be used" in said, said
        assert "That is not a card I can see" in said and "Type yes or no" in said and "Start?" in said, said
        assert "In all of MADE UP LAND: 3 plate readers." in said and "On your map: 2 plate readers." in said and "does not mean none there" in said, said
        assert sorted(os.listdir(card)) == ["lookout_upload.cfg", "maps"] and sorted(os.listdir(maps)) == ["cameras.cam", map_name], os.listdir(maps)
        assert sorted(os.listdir(os.path.join(work, "lookout-maps"))) == ["cameras.cam", map_name] and os.stat(keys).st_mtime == 1
        pack, _, wrong = map_pack.check_file(os.path.join(maps, map_name))
        assert wrong == [] and pack["name"] == "ELAN-MADE UP" and pack["zooms"] == list(range(11, 17))
        # The border's reach and half a mile, not the mark's four miles.
        edge = 0.5 / 69.05
        for key, want in (("south", 0.48 - edge), ("west", 0.47 - edge), ("north", 0.52 + edge), ("east", 0.53 + edge)):
            assert abs(pack[key] - want) < 2e-5, (key, pack[key], want)

        tool.ZOOMS = (11, 13)                                 # Fewer squares from here on: the rest is not about the drawing.
        # The same by options alone, over the first, with ten miles round it. The path as a terminal writes one dragged in.
        for typed in ("'%s' " % file, file.replace("-", "\\-") + " ", '"%s"' % file):
            assert tool.typed_path(typed) == file, typed
        spaced = os.path.join(work, "a state.osm.pbf")
        os.link(file, spaced)
        assert tool.typed_path(spaced.replace(" ", "\\ ") + " ") == spaced and tool.typed_path(spaced) == spaced and tool.typed_path("~/Downloads") == downloads
        os.remove(spaced)
        asks = ("--file", file, "--town", "\u00c9LAN MADE UP, MU", "--card", card, "--out", out)
        code, said = run(*asks, "--around", "ten", "--yes")
        assert code == 0 and "map called %s there already" % map_name in said and "about 10 miles (16 km) round it" in said, said
        pack = map_pack.check_file(os.path.join(maps, map_name))[0]
        assert abs(pack["south"] - (0.48 - 10 / 69.05)) < 2e-5
        with open(os.path.join(maps, map_name), "rb") as f:
            before = f.read()

        # Several of a name, told apart; one by its number. No border: the mark and a village's two miles.
        code, said = run("--file", file, "--town", "twin fork", "--which", "3", "--card", "none", "--out", out)
        assert code == 1 and "Twin Fork, village" in said and "in Madeup County" in said and "28 miles south of Bigmade" in said and "28 miles west of Bigmade" in said and "--which" in said, said
        with redirect_stdout(io.StringIO()):
            state_file = tool.StateFile(file, tool.walk(file))
        assert [tuple(round(v, 3) for v in p.box) for p in state_file.towns("Twin Fork")][0] == (0.971, 1.371, 1.029, 1.429)
        # The blocks are found by their numbers, and a file out of order is read whole instead.
        assert state_file.holding("ways", {31}) == [3] and state_file.holding("nodes", [11, 21]) == [1, 2] and state_file.holding("nodes", [0]) == []
        state_file.firsts["nodes"].reverse()
        assert state_file.holding("nodes", [11]) == [0, 1, 2]

        tool.ZOOMS = (11, 16)
        # Too big is told so, with a smaller one; "St." and "Saint" are one; no is no.
        code, said = run("--file", file, "--town", "saint wide", "--card", "none", "--out", out, answers=["2", "yes", "no"])
        assert code == 0 and "too big for one map" in said and "the middle of Saint Wide, 10 miles" in said and "Nothing was made" in said, said
        code, said = run("--file", file, "--town", "st wide", "--around", "town", "--card", "none", "--out", out)
        assert code == 1 and "Use --around middle" in said

        tool.ZOOMS = (11, 13)

        def kept():
            with open(os.path.join(maps, map_name), "rb") as f:
                assert f.read() == before
            assert sorted(os.listdir(maps)) == ["cameras.cam", map_name], os.listdir(maps)
            assert not [n for n in os.listdir(out) if n.startswith("drawing-") or n.endswith(".part")], os.listdir(out)

        # Files that are not whole, or not one.
        with open(file, "rb") as f:
            whole = f.read()
        bent = bytearray(whole)
        bent[-60] ^= 0xFF
        for name, data, why in (("cut", whole[:-20], "not whole"), ("head", whole[:len(whole) // 2], "not whole"), ("empty", b"", "not whole"),
                                ("page", b"<!DOCTYPE html><html>" * 20, "not a map data file"), ("bent", bytes(bent), "damaged inside")):
            path = os.path.join(work, name + ".osm.pbf")
            with open(path, "wb") as f:
                f.write(data)
            code, said = run("--file", path, "--town", "Bigmade", "--around", "town", "--card", card, "--out", out, "--yes")
            assert code == 1 and why in said, (name, said)
        code, said = run("--file", state(os.path.join(work, "undated.osm.pbf"), BLOCKS, dated=False), "--town", "Bigmade")
        assert code == 1 and "does not say what day" in said
        code, said = run("--file", state(os.path.join(work, "townless.osm.pbf"), BLOCKS[2:3]))
        assert code == 1 and "no towns in it" in said
        kept()

        # Another state's file on the card is not lost without a word; none mapped is said, and leaves what is there.
        none = state(os.path.join(work, "empty_land-261220.osm.pbf"), [("n", [(1, 0.5, 0.5, {"place": "town", "name": "Bare"}), (2, 0.5, 0.51, {})]), ("w", [(3, {"highway": "primary"}, [1, 2])])])
        with open(os.path.join(maps, "cameras.cam"), "rb") as f:
            marks = f.read()
        code, said = run("--file", none, "--town", "bare", "--around", "town", "--card", card, "--out", out, "--yes", answers=["yes"])
        assert code == 0 and "file already, for MADE UP LAND" in said and "yours is for EMPTY LAND" in said and "No plate reader or police or city camera is marked in all of EMPTY LAND" in said and "does not mean none there" in said, said
        code, said = run("--file", none, "--town", "bare", "--around", "town", "--card", card, "--out", out, "--yes", "--cameras", "keep")
        assert code == 0 and "the card keeps the file it has" in said
        with open(os.path.join(maps, "cameras.cam"), "rb") as f:
            assert f.read() == marks
        os.remove(os.path.join(maps, "bare.map"))
        kept()

        # Police and city cameras are in the file's second part, and are counted on the map too; a kind there is none of is not named.
        watch = {"man_made": "surveillance", "surveillance:type": "camera"}
        kinds = state(os.path.join(work, "kinds-261220.osm.pbf"), [("n", [(1, 0.5, 0.5, {"place": "town", "name": "Kindmade"}), (2, 0.5, 0.51, READER), (3, 0.501, 0.5, dict(watch, operator="Made Up Police")),
                      (4, 0.502, 0.5, dict(watch, operator="City of Made Up")), (5, 1.4, 1.4, dict(watch, operator="City of Made Up"))]), ("w", [(3, {"highway": "primary"}, [1, 2])])])
        code, said = run("--file", kinds, "--town", "kindmade", "--around", "town", "--card", "none", "--out", os.path.join(work, "kinds"), "--yes")
        assert code == 0 and "In all of KINDS: 1 plate reader, 1 police camera and 2 city cameras." in said and "On your map: 1 plate reader and 2 police or city cameras." in said, said

        own_list(work, here, file, none)

        # Whatever else the camera tool comes to say is passed on.
        main_of, make_cameras.main = make_cameras.main, lambda argv: print("%s: 3 plate readers, 12 police cameras, 9 with a direction, in 4 squares" % os.path.join(argv[-1], "cameras.cam")) or 0
        assert tool.list_cameras(file, "A", out)[1] == "3 plate readers and 12 police cameras"
        make_cameras.main = lambda argv: print("not made: no camera of any kind is mapped in what was given") or 1
        assert tool.list_cameras(file, "A", out) == (None, "", 0)
        make_cameras.main = lambda argv: print("words nobody thought of") or 0
        assert tool.list_cameras(file, "A", out)[1] == "the marks"
        make_cameras.main = main_of

        # A card pulled, filled, locked or giving back something else; the computer's disk full; Ctrl-C while it draws.
        go = asks + ("--around", "town", "--yes")
        copied, packed, same = make_map.copied, map_pack.pack_file, make_map.same

        def failing(error):
            def fail(*_):
                raise error
            return fail
        for error, why in ((OSError(errno.ENOSPC, "No space left on device"), "card is full"), (OSError(errno.EIO, "x"), "pulled out"), (FileNotFoundError(2, "x"), "pulled out")):
            def fail(*_):
                if "pulled" in why:
                    here.pop(card)
                raise error
            make_map.copied = fail
            code, said = run(*go)
            make_map.copied, here[card] = copied, ["msdos", True]
            assert code == 1 and why in said and "finished files are safe in" in said, said
            kept()
        make_map.same = lambda a, b: False
        code, said = run(*go)
        make_map.same = same
        assert code == 1 and "did not give back" in said and "try another card" in said
        kept()
        map_pack.pack_file = lambda *a: here.pop(card) and packed(*a)
        code, said = run(*go)
        map_pack.pack_file, here[card] = packed, ["msdos", True]
        assert code == 1 and "The card is gone" in said
        kept()
        map_pack.pack_file = failing(OSError(errno.ENOSPC, "No space left on device"))
        code, said = run(*go)
        assert code == 1 and "this computer's disk is full" in said
        map_pack.pack_file = failing(KeyboardInterrupt())
        code, said = run(*go)
        assert code == 130 and "Stopped. Nothing was left half made on the card." in said
        map_pack.pack_file = packed
        kept()
        here[card][1] = False
        code, said = run(*go)
        assert code == 1 and "slide the switch off LOCK" in said
        here[card][1] = True
        code, said = run("--file", file, "--town", "bigmade", "--around", "town", answers=[KeyboardInterrupt()])
        assert code == 130 and "Stopped." in said

        # Not a card: the computer's own disk, one of another format, a folder inside a card; nor may the work go on one.
        for path, why in ((work, "not a card this can see"), ("/", "not a card this can see"), (maps, "not a card this can see"), (wrong_card, "not formatted FAT32")):
            code, said = run("--file", file, "--town", "bigmade", "--around", "town", "--card", path)
            assert code == 1 and why in said, said
        code, said = run("--file", file, "--town", "bigmade", "--around", "town", "--card", card, "--out", os.path.join(card, "work"), "--yes")
        assert code == 1 and "not on the card" in said
        # No room, and no place for a seventeenth map, are said before anything is drawn.
        usage, tool.shutil.disk_usage = tool.shutil.disk_usage, lambda folder: usage(folder)._replace(free=10 ** 6 if folder == card else 10 ** 12)
        code, said = run(*go)
        assert code == 1 and "not enough room on the card" in said and "Start" not in said and "Drawing" not in said, said
        tool.shutil.disk_usage = lambda folder: usage(folder)._replace(free=10 ** 6)
        code, said = run(*go)
        tool.shutil.disk_usage = usage
        assert code == 1 and "not enough room on this computer" in said
        kept()
        for i in range(map_pack.PACKS_MOST):
            open(os.path.join(maps, "map-%d.map" % i), "w").close()
        code, said = run(*go)
        assert code == 1 and "The card has 16 maps" in said and "Drawing" not in said, said

        for i in range(map_pack.PACKS_MOST):
            os.remove(os.path.join(maps, "map-%d.map" % i))
        mended(work, card, here, file, go, kept)

        # What the computer says is mounted, on both.
        class Said:
            DEVNULL, SubprocessError = None, OSError

            def __init__(self, text):
                self.check_output = lambda *a, **k: text
        kept_process = tool.subprocess
        tool.subprocess = Said(b"/dev/disk3s1 on / (apfs, sealed, local, read-only)\n/dev/disk4s1 on /Volumes/NO NAME (1) (msdos, local, nodev, noowners)\n/dev/disk5s1 on /Volumes/B (exfat, local, read-only)\n")
        real = MOUNTS()
        assert real == [("/", "apfs", False), ("/Volumes/NO NAME (1)", "msdos", True), ("/Volumes/B", "exfat", False)], real
        tool.subprocess = Said(b"/dev/sda2 on / type ext4 (rw,relatime)\n/dev/sdb1 on /media/me/MY CARD type vfat (ro,nosuid,errors=remount-ro)\n")
        real = MOUNTS()
        assert real == [("/", "ext4", True), ("/media/me/MY CARD", "vfat", False)], real
        tool.subprocess = kept_process
        os.chdir("/")
    print("map helper: a made-up town found by name, its map and marks made and on a card, by questions and by options; what fails says so and leaves the card as it was")


MOUNTS = tool.mounts
if __name__ == "__main__":
    main()
