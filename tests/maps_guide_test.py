"""docs/MAPS.md: every link into it and out of it lands, the words it says the boards and the map maker say are theirs, its commands are there, and it stays short."""
import os
import re

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")


def read(*names):
    with open(os.path.join(ROOT, *names), encoding="utf-8") as f:
        return f.read()


def anchors(text):
    """Where a link can land, as GitHub names the headings, and the ones given by hand."""
    headings = re.findall(r"^#+ (.+)$", re.sub(r"```.*?```", "", text, flags=re.S), re.M)
    return {re.sub(r"[^\w\- ]", "", h.lower()).replace(" ", "-") for h in headings} | set(re.findall(r'<a id="([^"]+)">', text))


def said(text, heading):
    """The first column of the tables under a heading, each entry in its parts: a comma or three dots stand between them."""
    under = re.split(r"^#+ ", text.partition("\n### %s\n" % heading)[2], flags=re.M)[0]
    rows = [line.split("|")[1].strip() for line in under.splitlines() if line.startswith("| ")]
    return [part.strip() for row in rows if not row.startswith(("---", "It says", "The board says")) for part in re.split("[,\u2026]", row) if part.strip()]


def main():
    guide = read("docs", "MAPS.md")
    there, links = anchors(guide), 0
    pages = [os.path.join(at, n) for at in ("", "docs", "docs/releases", "web/flasher") for n in os.listdir(os.path.join(ROOT, at)) if n.endswith((".md", ".html"))]
    for page in pages:
        for link in re.findall(r"MAPS\.md#([\w-]+)", read(page)):
            links += 1
            assert link in there, "%s links to MAPS.md#%s, which is not there" % (page, link)
    assert links, "no page links into the guide"
    for link in re.findall(r"\]\(#([\w-]+)\)", guide):
        assert link in there, "the guide links to #%s, which is not there" % link
    for page, link in re.findall(r"\]\((\w+\.md)#([\w-]+)\)", guide):
        assert link in anchors(read("docs", page)), "the guide links to %s#%s, which is not there" % (page, link)

    # It is for somebody who has never used a terminal: short, and no line with options to type before the part for the others.
    easy, _, long_way = guide.partition("\n## For people who know a terminal\n")
    assert len(guide.split()) < 3500 and long_way, "%d words" % len(guide.split())
    assert re.findall(r"python3 [^\n`]*", easy) == ["python3 tools/map_helper.py", "python3 tools/map_pack.py pack"], re.findall(r"python3 [^\n`]*", easy)
    # What the 4.3" board needs of the handheld is said once, by the switches' own names, before anything is made.
    need = easy.partition("## What you need")[2].partition("\n## ")[0]
    for word, source in (("NODES + PHONE", "settings_app.h"), ("FLEET", "settings_app.h"), ("NODES", "connections_app.h"), ("SHARE POS", "connections_app.h")):
        assert word in need and '"%s"' % word in read("src", source), word
    assert "BOARD_43.md#set-it-up" in need and "PAIR_YOUR_BOARDS.md" in need
    # The way with nothing to install comes first, and its buttons are the page's own.
    page = read("web", "maps", "index.html")
    for button in ("Find", "Make my map", "Save to card", "Download the files instead"):
        assert "**%s**" % button in easy.partition("## In your browser")[2].partition("\n## ")[0] and ">%s</button>" % button in page, button
    # The steps that are done again have the card in them, and the map maker's questions are its own, in its order.
    steps = re.findall(r"^(\d)\. \*\*(.+?)\*\*", easy.partition("## Make them")[2].partition("\n## ")[0], re.M)
    assert [n for n, _ in steps] == list("12345678") and "terminal" in steps[2][1] and "card in the computer" in steps[3][1] and "steps 3 to 8" in easy, steps
    questions = [q.upper() for q in re.findall(r"^   - \*\*(.+?\?)\*\*", easy, re.M)]
    asks = re.findall(r'print\("(?:\\n)?(?:\d\. )?([A-Z ]+\?)\\n"\)', read("tools", "map_helper.py"))
    assert len(questions) == 5 and questions == asks, (questions, asks)
    # What stopped a reader who followed it: a password that does not show, a no that ends it, and a saved drive's page, which has CLOSER and no +.
    assert "**Nothing shows while you type.**" in easy
    rows = {row.split("|")[1].strip(): row.split("|")[2] for row in easy.splitlines() if row.startswith("| ")}
    assert "type no, do step 5 again" in rows["YOUR FILE HAS NOTHING IN ABOUT \u2026 OF THIS MAP"]
    for heading in ("NOT SHOWN THIS FAR OUT, NOT SHOWN SO FAR OUT", "SOME CAMERAS NOT SHOWN, SOME PLATE READERS NOT SHOWN"):
        assert "press +," in rows[heading].replace("Press", "press") and "CLOSER" in rows[heading], heading
    saved = easy.partition("\n## A saved drive's map\n")[2].partition("\n## ")[0]
    for word in ("CLOSER", "WHOLE", "NO MAP HERE"):
        assert word in saved and '"%s"' % word in read("src", "files_app.h") + read("src", "drive_track_page.h") + read("src", "manager_map.h"), word

    boards = "".join(read("src", n) for n in ("manager_map.h", "manager_way.h", "drive_app.h"))
    for heading in ("If there is no map", "If there are no marks"):
        words = [w for w in said(guide, heading) if w.isupper()]
        assert len(words) > 4, (heading, words)
        for each in words:
            assert each in boards, "no board says: %s" % each
    maker = read("tools", "map_helper.py")
    words = [w for w in said(guide, "What the map maker says") if not w.startswith(("`", "A Mac offers"))]
    assert len(words) > 3, words
    for each in words:
        assert each in maker, "the map maker does not say: %s" % each

    commands = re.findall(r"python3 (tools/\w+\.py)([^\n`]*)", guide)
    assert len({tool for tool, _ in commands}) == 4, commands
    for tool, rest in commands:
        for option in re.findall(r"--[a-z]+", rest):
            assert option in read(tool), "%s has no %s" % (tool, option)
    print("maps guide: %d links into it land, it is %d words, and the words and commands it gives are the boards' and the tools' own" % (links, len(guide.split())))


if __name__ == "__main__":
    main()
