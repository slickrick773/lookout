"""tools/map_pack.py: a map pack made, checked and listed. Made-up squares within a degree of nought only."""
import io
import os
import shutil
import sys
import tempfile
import zipfile
from contextlib import redirect_stdout

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))
import map_pack as tool

# The manifest the board's own test reads (tests/manager_packs_test.cpp), to the byte.
TOWN = {"name": "MADE-UP TOWN", "south": 0.49, "west": 0.49, "north": 0.51, "east": 0.51, "zooms": [12, 13, 14], "squares": 6,
        "bytes": 6 * 131072, "source-date": "2026-12-20", "style": "LOOKOUT DARK 1", "credit": "(C) A MADE-UP MAP, NOT A PLACE"}
TOWN_TEXT = ("lookout-map-pack=1\nname=MADE-UP TOWN\nsouth=0.4900000\nwest=0.4900000\nnorth=0.5100000\neast=0.5100000\n"
             "zooms=12-14\nsquares=6\nbytes=786432\nsource-date=2026-12-20\nstyle=LOOKOUT DARK 1\ncredit=(C) A MADE-UP MAP, NOT A PLACE\n")


def squares(root, box, zooms, credit=None):
    """Made-up squares for every square the box touches, each its own bytes."""
    count = 0
    for zoom in zooms:
        c0, r0, c1, r1 = tool.squares_of(box, zoom)
        for column in range(c0, c1 + 1):
            os.makedirs(os.path.join(root, str(zoom), str(column)), exist_ok=True)
            for row in range(r0, r1 + 1):
                with open(os.path.join(root, str(zoom), str(column), "%d.565" % row), "wb") as f:
                    f.write(bytes(((zoom + column + row) & 0xFF,)) * tool.SQUARE_BYTES)
                count += 1
    if credit:
        with open(os.path.join(root, "credit.txt"), "w") as f:
            f.write(credit + "\n")
    return count


def run(*argv):
    out = io.StringIO()
    with redirect_stdout(out):
        code = tool.main(list(argv))
    return code, out.getvalue()


def refused(text):
    try:
        tool.read_manifest(text.encode())
    except ValueError as error:
        return str(error)
    return None


def main():
    # The squares a box touches, as the renderer has them, at every zoom; edges on nought among them.
    assert tool.squares_of((0.49, 0.49, 0.51, 0.51), 10) == (513, 510, 513, 510)
    assert tool.squares_of((-0.01, -0.01, 0.0, 0.0), 16) == (32766, 32768, 32768, 32769)
    try:
        import render_squares
        for box in ((0.49, 0.49, 0.51, 0.51), (-0.3, -0.2, 0.0, 0.0), (0.0, 0.0, 0.25, 0.5), (-0.731, 0.113, -0.702, 0.158), (0.001, -0.999, 0.999, -0.001)):
            for zoom in range(0, 19):
                assert tool.squares_of(box, zoom) == render_squares.squares_of(box, zoom), (box, zoom)
    except ImportError:
        print("map pack: no numpy here, so the renderer's own arithmetic was not held against this")
    # A place from a pixel and back.
    north, east = tool.place(*tool.world(0.3, -0.7, 16), 16)
    assert abs(north - 0.3) < 1e-9 and abs(east + 0.7) < 1e-9

    # The manifest: written as the board's test has it, and read back the same.
    assert tool.manifest_text(TOWN) == TOWN_TEXT and tool.read_manifest(TOWN_TEXT.encode()) == TOWN
    assert sum(1 for _ in tool.expected(TOWN)) == 6 and len(TOWN_TEXT) < tool.MANIFEST_MOST
    assert tool.zooms_text([8, 11, 12, 13, 16]) == "8,11-13,16" and tool.zooms_of("8, 11-13,16") == [8, 11, 12, 13, 16]
    assert "no name" in refused(TOWN_TEXT.replace("name=", "name ="))                       # Nothing is trimmed: the board trims nothing.
    assert "first line" in refused(TOWN_TEXT.replace("lookout-map-pack=1\n", "")) and "format 2" in refused(TOWN_TEXT.replace("pack=1", "pack=2"))
    assert "no credit" in refused(TOWN_TEXT.replace("credit=", "#credit=")) and "bounds" in refused(TOWN_TEXT.replace("north=0.51", "north=0.48"))
    assert "over" in refused(TOWN_TEXT + "#" * 1024) and "zooms" in refused(TOWN_TEXT.replace("12-14", "12-19"))
    assert "name" in refused(TOWN_TEXT.replace("MADE-UP TOWN", "A" * 25)) and "date" in refused(TOWN_TEXT.replace("2026-12-20", "LAST WEEK"))
    assert refused(TOWN_TEXT.replace("\n", "\r\n") + "later-key=kept for a later format\n") is None     # A key not known is passed by.
    # A folder's name the board takes, and one made from a pack's name.
    assert tool.folder_named("made-up-town") and not tool.folder_named("16") and not tool.folder_named("a" * 25) and not tool.folder_named("two words")
    assert tool.folder_for("MADE-UP TOWN") == "made-up-town" and tool.folder_for("2026") == "pack-2026" and tool.folder_named(tool.folder_for("A (very) long name, of a made-up place!"))

    with tempfile.TemporaryDirectory() as work:
        # A pack made from squares and the box they were drawn for.
        town = os.path.join(work, "made-up-town")
        count = squares(town, (0.49, 0.49, 0.51, 0.51), (12, 13, 14), credit="(C) A MADE-UP MAP, NOT A PLACE")
        pack, wrong = tool.make(town, "MADE-UP TOWN", "2026-12-20", box=(0.49, 0.49, 0.51, 0.51), style="LOOKOUT DARK 1")
        assert count == 6 and wrong == [] and pack == TOWN
        with open(os.path.join(town, "pack.txt")) as f:
            assert f.read() == TOWN_TEXT
        # And one from squares alone: its bounds are worked out, and touch those squares and no others.
        coast = os.path.join(work, "made-up-coast")
        count = squares(coast, (-0.31, -0.42, -0.22, -0.30), (11, 12, 13, 14, 15))
        code, said = run("make", coast, "--name", "MADE-UP COAST", "--source-date", "2026-11-02", "--credit", "(C) A MADE-UP MAP, NOT A PLACE", "--zip")
        assert code == 0 and "wrong" not in said, said
        made = tool.read_manifest(open(os.path.join(coast, "pack.txt"), "rb").read())
        assert made["squares"] == count and made["bytes"] == count * 131072 and made["style"] == "UNKNOWN" and made["zooms"] == [11, 12, 13, 14, 15]
        assert all(tool.squares_of(tool.box_of(made), z) == tool.squares_of((-0.31, -0.42, -0.22, -0.30), z) for z in range(11, 16))
        assert -0.32 < made["south"] < -0.31 and -0.22 < made["north"] < -0.21          # Out to its squares' own edges.
        # Its zip: one folder, named for the pack, whole.
        packed = os.path.join(work, "made-up-coast.zip")
        with zipfile.ZipFile(packed) as z:
            names = z.namelist()
        assert len(names) == count + 1 and all(n.startswith("made-up-coast/") for n in names) and "made-up-coast/pack.txt" in names
        assert run("check", packed)[0] == 0 and os.path.getsize(packed) < count * 131072 // 20
        # Refused before anything is written: no credit to be had, and a name too long.
        bare = os.path.join(work, "bare")
        squares(bare, (0.1, 0.1, 0.11, 0.11), (14,))
        assert run("make", bare, "--name", "BARE", "--source-date", "2026-11-02")[0] == 1 and not os.path.exists(os.path.join(bare, "pack.txt"))
        assert run("make", bare, "--name", "B" * 25, "--source-date", "2026-11-02", "--credit", "X")[0] == 1 and not os.path.exists(os.path.join(bare, "pack.txt"))

        # A card's maps folder: the two packs, squares with no manifest as cards had before, and a folder that is nothing.
        card = os.path.join(work, "card")
        maps = os.path.join(card, "maps")
        os.makedirs(maps)
        shutil.copytree(town, os.path.join(maps, "made-up-town"))
        with zipfile.ZipFile(packed) as z:
            z.extractall(maps)
        old = squares(maps, (0.7, 0.7, 0.72, 0.72), (13, 14), credit="(C) AN OLDER MADE-UP MAP")
        os.makedirs(os.path.join(maps, "notes"))
        found = {label: (pack, len(held), wrong, note) for label, pack, held, wrong, note in tool.look(card)}
        assert set(found) == {"(no manifest)", "made-up-town", "made-up-coast", "notes"}, found
        assert found["made-up-town"][0] == TOWN and found["made-up-coast"][0] == made and all(not f[2] for f in found.values())
        assert found["(no manifest)"][1] == old and "13-14" in found["(no manifest)"][3] and "OLDER" in found["(no manifest)"][3]
        assert "passes it by" in found["notes"][3]
        code, said = run("check", card)
        assert code == 0 and said.count("whole:") == 2, said
        code, said = run("list", maps)
        assert code == 0 and "MADE-UP TOWN" in said and "MADE-UP COAST" in said and "2026-11-02" in said and "0.8 MB" in said, said

        # What check finds: a square gone, one cut short, one the manifest does not have, and a manifest that miscounts.
        inside = os.path.join(maps, "made-up-town")
        c0, r0, c1, r1 = tool.squares_of((0.49, 0.49, 0.51, 0.51), 14)
        os.remove(os.path.join(inside, "14", str(c0), "%d.565" % r0))
        with open(os.path.join(inside, "13", str(c0 >> 1), "%d.565" % (r0 >> 1)), "wb") as f:
            f.write(b"\0" * 100)
        os.makedirs(os.path.join(inside, "14", str(c1 + 3)))
        with open(os.path.join(inside, "14", str(c1 + 3), "%d.565" % r1), "wb") as f:
            f.write(b"\0" * tool.SQUARE_BYTES)
        code, said = run("check", maps)
        assert code == 1 and "1 squares missing: 14/%d/%d" % (c0, r0) in said and "1 squares not 131072 bytes: 13/" in said, said
        assert "1 squares the manifest does not say it has: 14/%d/%d" % (c1 + 3, r1) in said and said.count("whole:") == 1
        with open(os.path.join(maps, "made-up-coast", "pack.txt"), "w") as f:
            f.write(tool.manifest_text(dict(made, squares=made["squares"] + 1)))
        assert "its bounds and zooms come to %d" % made["squares"] in run("check", os.path.join(maps, "made-up-coast"))[1]
        # A square of the old kind cut short is said too, and a folder named as a zoom is no pack.
        os.rename(os.path.join(maps, "made-up-coast"), os.path.join(work, "77"))
        _, _, wrong = tool.look(os.path.join(work, "77"))[0][1:4]
        assert any("folder's name" in line for line in wrong)
        # More packs than the board reads.
        many = os.path.join(work, "many")
        for i in range(tool.PACKS_MOST + 1):
            os.makedirs(os.path.join(many, "pack-%d" % i))
            with open(os.path.join(many, "pack-%d" % i, "pack.txt"), "w") as f:
                f.write(TOWN_TEXT)
        assert any("the board reads %d" % tool.PACKS_MOST in line for _, _, _, wrong, _ in tool.look(many) for line in wrong)
        one_file(work)
    print("map pack: a pack made from squares with and without their box, zipped, checked whole and checked damaged; a card's maps folder listed")


def one_file(work):
    """A pack in one file: every square in it, equal ones once, and damage said."""
    town, box = os.path.join(work, "one", "town"), (0.49, 0.49, 0.51, 0.51)
    os.makedirs(town)
    squares(town, box, (12, 13, 14), "(C) A MADE-UP MAP, NOT A PLACE")
    run("make", town, "--name", "MADE-UP TOWN", "--source-date", "2026-12-20", "--box", *map(str, box), "--style", "LOOKOUT DARK 1")
    for hidden in (("14", ".DS_Store"), ("14", "._" + os.listdir(os.path.join(town, "14"))[0]), ("._14",)):    # A Mac's own, as it leaves them on a card.
        open(os.path.join(town, *hidden), "w").close()
    code, said = run("pack", town)
    path = os.path.join(work, "one", "made-up-town.map")
    assert code == 0 and "read back whole" in said and os.path.exists(path) and not os.path.exists(path + ".part"), said
    with open(path, "rb") as f:
        data = f.read()
    assert data[:1024] == TOWN_TEXT.replace("pack=1", "pack=2", 1).encode().ljust(1024, b"\n") and len(data) % 512 == 0
    # By hand, as the board finds them: the third zoom's own rows and columns, from the list alone.
    pack = tool.read_manifest(data[:1024], tool.ONE_FILE)
    keys, blocks = list(tool.in_order(pack)), set()
    assert len(keys) == 6 and [k[0] for k in keys] == sorted(k[0] for k in keys)
    for i, (zoom, column, row) in enumerate(keys):
        block, length = tool.PLACE.unpack_from(data, 1024 + 8 * i)
        blocks.add(block)
        assert tool.zlib.decompress(data[block * 512:block * 512 + length]) == bytes(((zoom + column + row) & 0xFF,)) * tool.SQUARE_BYTES
    assert len(blocks) == len({sum(k) & 0xFF for k in keys})              # Equal squares are in it once.
    code, said = run("check", path)
    assert code == 0 and "whole:" in said, said
    assert "MADE-UP TOWN" in run("list", os.path.join(work, "one"))[1]    # Beside folders, in a maps folder.
    # One byte changed in a square, one place past the end, and a file cut short.
    block, _ = tool.PLACE.unpack_from(data, 1024)
    bad = bytearray(data)
    bad[block * 512 + 20] ^= 1
    past = bytearray(data)
    tool.PLACE.pack_into(past, 1024 + 8 * 5, 1 << 30, 100)
    for damaged, want in ((bad, "do not unpack whole"), (past, "1 squares that do not unpack whole"), (data[:1040], "ends inside its list"), (data[:600] + b"\n" * 9, "ends inside its list")):
        with open(path, "wb") as f:
            f.write(damaged)
        code, said = run("check", path)
        assert code == 1 and want in said, said
    # A pack that is not whole is not packed, and what was there stays.
    os.remove(os.path.join(town, "14", str(keys[-1][1]), "%d.565" % keys[-1][2]))
    code, said = run("pack", town)
    assert code == 1 and "squares missing" in said and os.path.getsize(path) == 609 and not os.path.exists(path + ".part"), said


if __name__ == "__main__":
    main()
