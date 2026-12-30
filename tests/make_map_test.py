"""tools/make_map.py: one command from an extract to a map on a card. The drawing is made up; nought only."""
import io
import os
import sys
import tempfile
from contextlib import redirect_stdout

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))
sys.path.insert(0, os.path.dirname(__file__))
import make_map as tool
import map_pack
from map_pack_test import squares

BOX = ("0.49", "0.49", "0.51", "0.51")


def draw(argv):
    """As render_squares.main: squares for the box, and a manifest beside them."""
    box, zooms = tuple(float(v) for v in argv[3:7]), map_pack.zooms_of(argv[argv.index("--zooms") + 1])
    squares(argv[1], box, zooms, "(C) A MADE-UP MAP, NOT A PLACE")
    return 1 if map_pack.make(argv[1], argv[argv.index("--pack") + 1], argv[argv.index("--source-date") + 1], box, "MADE UP")[1] else 0


def run(*argv, by=draw):
    said = io.StringIO()
    with redirect_stdout(said):
        code = tool.main(argv, by)
    return code, said.getvalue()


def main():
    with tempfile.TemporaryDirectory() as work:
        card, out = os.path.join(work, "card"), os.path.join(work, "out")
        os.makedirs(os.path.join(card, "maps", "older"))
        with open(os.path.join(card, "maps", "older", "pack.txt"), "w") as f:
            f.write("kept")
        ask = ("made-up.osm.pbf", "MADE-UP TOWN", "--box", *BOX, "--zooms", "12-14", "--source-date", "2026-12-20", "--out", out)
        code, said = run(*ask, "--card", card)
        there = os.path.join(card, "maps", "made-up-town.map")
        assert code == 0 and "read back whole" in said and "the same read back" in said, said
        assert os.listdir(out) == ["made-up-town.map"] and tool.same(os.path.join(out, "made-up-town.map"), there)
        assert sorted(os.listdir(os.path.join(card, "maps"))) == ["made-up-town.map", "older"]
        assert map_pack.check_file(there)[2] == []
        # Again over the first; then a drawing that fails, which leaves both as they were.
        assert run(*ask, "--card", card)[0] == 0
        assert run(*ask, "--card", card, by=lambda argv: 1)[0] == 1 and os.listdir(out) == ["made-up-town.map"] and map_pack.check_file(there)[2] == []
        # No card there is said before anything is drawn.
        code, said = run(*ask, "--card", os.path.join(work, "none"), by=lambda argv: 1 / 0)
        assert code == 1 and "no card at" in said
        # A card that gives back something else, and one with no place left for another map.
        kept, tool.same = tool.same, lambda one, other: False
        code, said = run(*ask, "--card", card)
        tool.same = kept
        assert code == 1 and "did not give back" in said and map_pack.check_file(there)[2] == [] and not os.path.exists(there + ".part")
        os.remove(there)
        for i in range(map_pack.PACKS_MOST - 1):
            open(os.path.join(card, "maps", "map-%d.map" % i), "w").close()
        code, said = run(*ask, "--card", card)
        assert code == 1 and "take one off first" in said and not os.path.exists(there)
        for bad in (("a", "b"), ("a", "N" * 25, "--box", *BOX), ("a", "N", "--box", "1")):
            try:
                run(*bad)
                assert False
            except SystemExit:
                pass
    print("make map: drawn, packed and on the card in one command, read back; a failed drawing, a bad card and a full one leave what was there")


if __name__ == "__main__":
    main()
