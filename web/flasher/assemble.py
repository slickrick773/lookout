#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Put the Lookout flasher together as a folder a local web server serves.

  python3 web/flasher/assemble.py OUT_DIR [--handheld DIR] [--nodes FILE] [--card FOLDER] [--xiao DIR] [--tdongle DIR] [--manager43 DIR] [--s31zero DIR] [--bench]

  DIR is a PlatformIO build folder: firmware/ws_c5_35/.pio/build/lookout for
  the handheld, firmware/xiao_c5_node/.pio/build/node and .../node_tdongle for
  the nodes. Each is laid out under OUT_DIR/packs/<kind>/ with a plan.json the
  page reads (what goes where, how long, the SHA-256 and MD5 each must have, the
  commit, and when the pack was put together: the page shows both beside Write and
  warns of an old pack), and OUT_DIR/packs/index.json lists the packs. Refuses:
  - an image that holds this computer's home folder path;
  - a tree with changes not committed under firmware/, src/, kit/ or skateboard.pin;
  - a handheld program without the stamp of the commit checked out now (or with
    the stamp of a tree with changes); a node program whose own mark names
    another board;
  - a table with no otadata, no first program slot, or a program too large for it;
  - anything aimed below 0x2000 or into the saved settings (nvs).
The start-up choice (otadata) is written blank so the bootloader runs the first
slot, where the program goes; nvs is never written.

--nodes FILE is the handheld's fifth piece: the radio nodes' signed images in one file
(tools/node_pack.py; tools/card_pack.py makes it from the files it has just signed), for the
`nodes` part of the handheld's table (docs/NODE_UPDATES.md). Refused unless every image in it
is the one its description says, is signed by the key in src/node_update_key.h, is for a node
board with a pack of its own, and was built from the commit checked out now. A handheld whose
table has that part is not packed without the file, except with --bench: the board then keeps
what the part held. A handheld whose table has no such part is packed as before, in four pieces.

--card FOLDER is a card pack's folder (tools/card_pack.py): what goes in a handheld's card's top
folder. Its files are laid out under OUT_DIR/packs/handheld/card/, and under packs/manager43/card/
for the 4.3" one, and named in that handheld's plan, each with its size and SHA-256, so the page can put them on the card through the cable
(docs/CARD_OVER_USB.md). Refused unless the pack is whole by its own list (lookout_card.json),
was made at the commit checked out now, holds only names and sizes a handheld takes that way,
and its node images are this commit's, signed by the key in src/node_update_key.h, and of one
signing with --nodes. Refused too while the notice beside the makers' names still carries the
line that waits for the owner, except with --bench. Without --card the folder is made as it
was before, and card files left there by an earlier run are taken away.

--manager43 DIR is the 4.3" ESP32-S31 board's pack, from an ESP-IDF build folder made with -DS31_OTA=1 and
sdkconfig.ota (firmware/s31_43c_manager): the four pieces that move a board to the table with two places for
its program, so that it can then update itself without the cable (src/manager_ota.h): the bootloader at
0x2000, the table at 0x8000, the program at 0x10000 and a blank start-up choice at 0xbf0000. Refused unless
the table is that layout and the program's own mark says it is this board's, from the commit checked out now.
Nothing in it is signed and nothing need be: the cable writes what it is given. The pack is laid out and
described as the others are, and the page writes it as it does them.

--s31zero DIR is the ESP32-S31-Zero node's pack, from an ESP-IDF build folder (firmware/s31_zero_node). It is a node's
pack in every other way: its program's marks must name this board, its build and the commit checked out now.

--bench adds bench_boards.json, a bench's own boards by tail, so the page names them and
refuses a pack of another kind on one: {"aa:bb:cc": ["handheld", "what it is called"]},
kinds handheld, xiao, tdongle. The file is kept beside this script and is not tracked.
Never for a release: without --bench the folder is made without that list, and one left
there by an earlier run is taken away.

Serve OUT_DIR on this computer only:
  python3 -m http.server 8765 --bind 127.0.0.1 --directory OUT_DIR
"""
import argparse, hashlib, json, os, re, shutil, struct, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.realpath(os.path.join(HERE, "..", ".."))
CARD_KINDS = ("handheld", "manager43")                              # The two handhelds: each has a card, and takes its files through its cable.
SITE_FILES = ("index.html", "app.mjs", "flasher.mjs", "rom.mjs", "md5.mjs", "card_put.mjs", "card_step.mjs", "pair_step.mjs")
MAPS_FILES = ("index.html", "app.mjs", "ask.mjs", "card.mjs", "map_draw.mjs", "map_file.mjs", "worker.mjs")       # The map maker, web/maps: a page of its own beside this one.
BENCH_BOARDS = "bench_boards.json"
BOOTLOADER_AT, TABLE_AT = 0x2000, 0x8000
FLASH_BYTES = {"handheld": 16 << 20, "xiao": 8 << 20, "tdongle": 8 << 20, "manager43": 16 << 20, "s31zero": 32 << 20}
CHIP = {"manager43": "esp32s31", "s31zero": "esp32s31"}             # Every other pack is an ESP32-C5's.
# Where a build folder keeps its three files. PlatformIO's names unless said; the ESP32-S31 boards are built by ESP-IDF.
BUILD_FILES = {"manager43": ("bootloader/bootloader.bin", "partition_table/partition-table.bin", "s31_43c_manager.bin"),
               "s31zero": ("bootloader/bootloader.bin", "partition_table/partition-table.bin", "s31_zero_node.bin")}
MANAGER, MANAGER_BOARD = "manager43", 1
# The 4.3" board's table with two places for its program (firmware/s31_43c_manager/partitions_ota.csv), as
# (label, type, subtype, offset, size). A table that is anything else is not packed.
MANAGER_LAYOUT = (("nvs", 1, 2, 0x9000, 0x6000), ("phy_init", 1, 1, 0xF000, 0x1000), ("ota_0", 0, 0x10, 0x10000, 0x5F0000),
                  ("ota_1", 0, 0x11, 0x600000, 0x5F0000), ("otadata", 1, 0, 0xBF0000, 0x2000))
BOARD_MARK = re.compile(rb"LOOKOUT-BOARD-IMAGE board=(\d{1,3}) build=([0-9A-Za-z.+-]{1,40})\x00")
NODE_BOARD = {"xiao": 1, "tdongle": 2, "s31zero": 3}
NODES_FILE, NODES_PART, NODES_TYPE = "nodes.bin", "nodes", 0x40
CARD_FOLDER = "card"
# What a handheld takes through its cable, and how large each may be (src/card_put.h; the tests compare the two).
CARD_MOST = {"vendors.bin": 8 << 20, "vendors_notice.txt": 64 << 10, "lookout_card.json": 64 << 10,
             **{"lookout_node_%d.%s" % (board, end): most for board in (1, 2, 3) for end, most in (("bin", 3264 << 10), ("upd", 1023))}}
NODE_MARK = re.compile(rb"LOOKOUT-NODE-IMAGE build=(\d{1,5}) board=(\d{1,3})\x00")


class Refused(Exception):
    pass


def parse_table(raw):
    found = []
    for at in range(0, len(raw) - 31, 32):
        if raw[at:at + 2] != b"\xAA\x50":
            break
        kind, sub, offset, size = struct.unpack_from("<BBII", raw, at + 2)
        found.append({"label": raw[at + 12:at + 28].split(b"\0")[0].decode("ascii", "replace"),
                      "type": kind, "subtype": sub, "offset": offset, "size": size})
    return found


def plan_pieces(bootloader, table_raw, firmware, flash_bytes, nodes=None):
    """[(file, offset, bytes)] in write order, and the nvs region; or Refused."""
    table = parse_table(table_raw)
    if not table:
        raise Refused("partitions.bin is not a partition table")
    by = {p["label"]: p for p in table}
    apps = [p for p in table if p["type"] == 0]
    otadata = next((p for p in table if p["type"] == 1 and p["subtype"] == 0), None)
    nvs = next((p for p in table if p["type"] == 1 and p["subtype"] == 2), None)
    if not apps or not otadata:
        raise Refused("the table needs a program slot and an otadata")
    if not bootloader or bootloader[0] != 0xE9 or not firmware or firmware[0] != 0xE9:
        raise Refused("bootloader.bin or firmware.bin is not an image")
    if len(bootloader) > TABLE_AT - BOOTLOADER_AT:
        raise Refused("the bootloader runs into the table")
    if len(firmware) > apps[0]["size"]:
        raise Refused("the program does not fit its slot")
    pieces = [("bootloader.bin", BOOTLOADER_AT, bootloader), ("partitions.bin", TABLE_AT, table_raw),
              ("otadata.bin", otadata["offset"], b"\xFF" * otadata["size"]), ("firmware.bin", apps[0]["offset"], firmware)]
    if nodes is not None:
        part = by.get(NODES_PART)
        if not part or part["type"] != NODES_TYPE:
            raise Refused("the table has no part for the node images")
        if len(nodes) > part["size"] or len(nodes) % 4:
            raise Refused("the node images do not fit their part of the table")
        pieces.append((NODES_FILE, part["offset"], nodes))
    for name, offset, data in pieces:
        if offset < BOOTLOADER_AT or offset + len(data) > flash_bytes:
            raise Refused("%s would go outside 0x2000 to the end of the flash" % name)
        if nvs and offset < nvs["offset"] + nvs["size"] and nvs["offset"] < offset + len(data):
            raise Refused("%s would overwrite the saved settings" % name)
    return pieces, nvs, by


def commit_now(root):
    """The commit checked out, refusing a tree with changes to what goes into an image."""
    commit = subprocess.check_output(["git", "-C", root, "rev-parse", "HEAD"], text=True).strip()
    changed = subprocess.check_output(["git", "-C", root, "status", "--porcelain", "--untracked-files=no", "--",
                                       "firmware", "src", "kit", "skateboard.pin"], text=True).strip()
    if changed:
        raise Refused("the tree has changes not committed under firmware/, src/, kit/ or skateboard.pin")
    return commit


def node_mark(firmware, kind):
    """(build, board) from a node image's own mark, refusing one for another board."""
    found = NODE_MARK.findall(firmware)
    if len(found) != 1:
        raise Refused("the node program carries no single LOOKOUT-NODE-IMAGE mark")
    build, board = int(found[0][0]), int(found[0][1])
    if board != NODE_BOARD[kind]:
        raise Refused("the node program is marked for board %d, not the %s (%d)" % (board, kind, NODE_BOARD[kind]))
    return build, board


IMAGE_MARK = re.compile(rb"(LOOKOUT|SKINWALKER)-IMAGE kind=([a-z0-9-]{1,20}) build=([0-9A-Za-z.+-]{1,40})\x00")


def image_mark(firmware, kind, commit):
    """The program's own word for what it is: this product's, for this board, from this commit."""
    found = set(IMAGE_MARK.findall(firmware))
    if len(found) != 1:
        raise Refused("the %s program carries no single LOOKOUT-IMAGE mark: build it again" % kind)
    product, said, build = (x.decode() for x in found.pop())
    if product != "LOOKOUT":
        raise Refused("that is a %s program, not Lookout's" % product.capitalize())
    if said != kind:
        raise Refused("the program is marked for the %s, not the %s" % (said, kind))
    short = commit[:7].upper()
    if build.endswith("+"):
        raise Refused("the %s program was built from a tree with changes not committed (%s)" % (kind, build))
    if not build.endswith("-" + short):
        raise Refused("the %s program is build %s, not %s, the commit checked out now: build it again" % (kind, build, short))
    return build


def board_mark(firmware, commit):
    """The 4.3" board's program by its own word (firmware/s31_43c_manager, the mark tools/board_image.py reads):
    this board's, from this commit, and built to update itself."""
    found = set(BOARD_MARK.findall(firmware))
    if len(found) != 1:
        raise Refused("the %s program carries no single LOOKOUT-BOARD-IMAGE mark: build it with -DS31_OTA=1" % MANAGER)
    board, build = found.pop()
    board, build = int(board), build.decode()
    if board != MANAGER_BOARD:
        raise Refused("the program is marked for board %d, not the %s (%d)" % (board, MANAGER, MANAGER_BOARD))
    short = commit[:7].upper()
    if build.endswith("+"):
        raise Refused("the %s program was built from a tree with changes not committed (%s)" % (MANAGER, build))
    if not build.upper().endswith("-" + short):
        raise Refused("the %s program is build %s, not %s, the commit checked out now: build it again" % (MANAGER, build, short))
    return build


def manager_layout(table_raw):
    """Refused unless the table is the 4.3" board's with two places for its program."""
    found = tuple((p["label"], p["type"], p["subtype"], p["offset"], p["size"]) for p in parse_table(table_raw))
    if found != MANAGER_LAYOUT:
        raise Refused("the %s table is not the one with two places for the program (partitions_ota.csv): build with sdkconfig.ota" % MANAGER)


def check_stamp(firmware, commit):
    short = commit[:7].upper().encode()
    if short + b"+\0" in firmware:
        raise Refused("the program was built from a tree with changes not committed (%s+)" % short.decode())
    if short + b"\0" not in firmware:
        raise Refused("the program does not carry the stamp of %s, the commit checked out now: build it again" % short.decode())


def node_images(nodes, commit, key_header=None):
    """[{board, build, bytes}] of a file of node images, each checked: the image its description says, signed
    by the key the firmware carries, for a node board that has a pack of its own, built from this commit."""
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    wrote, sys.dont_write_bytecode = sys.dont_write_bytecode, True   # The tools leave nothing beside themselves.
    try:
        import node_pack
    finally:
        sys.path.pop(0)
        sys.dont_write_bytecode = wrote
    try:
        found = node_pack.images_of(nodes, node_pack.public_point(key_header or node_pack.HEADER))
    except node_pack.Refused as why:
        raise Refused("the node images: %s" % why)
    kinds = {board: kind for kind, board in NODE_BOARD.items()}
    for board, build, image in found:
        if board not in kinds:
            raise Refused("a node image is for board %d, which has no pack of its own" % board)
        image_mark(image, kinds[board], commit)
        if node_mark(image, kinds[board]) != (build, board):
            raise Refused("the node image for the %s is not the build its file names" % kinds[board])
    return [{"board": board, "build": build, "bytes": len(image)} for board, build, image in found]


def card_files(folder, commit, nodes=None, bench=False, home=b"", key_header=None):
    """What the plan says of a card pack, and [(name, bytes)] in the order the page sends them: the notice
    and the names first, the node images, the pack's own list last. Refused unless the pack is whole, of
    this commit, and holds nothing a handheld would not take through its cable."""
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    wrote = sys.dont_write_bytecode
    sys.dont_write_bytecode = True                       # The tools leave nothing beside themselves.
    try:
        import card_pack
    finally:
        sys.path.pop(0)
        sys.dont_write_bytecode = wrote
    packer = card_pack.node_pack
    try:
        listed = card_pack.read_pack(folder)             # Every file there, and the size and SHA-256 its list says.
    except card_pack.Refused as why:
        raise Refused("the card pack: %s" % why)
    if listed.get("source") != commit[:7] and not bench:
        raise Refused("the card pack was made at %s, not at %s, the commit checked out now: make it again"
                      % (listed.get("source") or "no commit", commit[:7]))
    def read(name):
        with open(os.path.join(folder, name), "rb") as held:
            return held.read()
    entries = {f["name"]: f for f in listed["files"]}
    entries[card_pack.MANIFEST] = {"name": card_pack.MANIFEST, "what": "the list of the card's files"}
    data = {name: read(name) for name in entries}
    for name, held in data.items():
        if name not in CARD_MOST:
            raise Refused("the card pack holds %s, which a handheld does not take through its cable" % name)
        if not held or len(held) > CARD_MOST[name]:
            raise Refused("the card pack's %s is %d bytes, and a handheld takes %d at most" % (name, len(held), CARD_MOST[name]))
        if home and home in held:
            raise Refused("the card pack's %s contains this computer's home folder path" % name)
    # The names are a names file, and go with their notice; the notice has nothing left for the owner to settle.
    if card_pack.NAMES in data:
        if card_pack.names_prefixes(data[card_pack.NAMES]) is None:
            raise Refused("the card pack's %s is not a names file" % card_pack.NAMES)
        if card_pack.NOTICE not in data:
            raise Refused("the card pack carries the makers' names without their notice")
    if card_pack.UNSETTLED.encode() in data.get(card_pack.NOTICE, b"") and not bench:
        raise Refused("the notice with the makers' names still carries the line that waits for the owner (%s): settle it, or say --bench"
                      % card_pack.UNSETTLED)
    # Each node image as a node's own pack must be: the one its description says, signed by the key the
    # firmware carries, for a node board with a pack of its own, built from this commit.
    kinds = {board: kind for kind, board in NODE_BOARD.items()}
    point = packer.public_point(key_header or packer.HEADER)
    images = sorted(name for name in data if name.endswith(".upd"))
    if sorted(name[:-4] + ".bin" for name in images) != sorted(name for name in data if name.startswith("lookout_node_") and name.endswith(".bin")):
        raise Refused("the card pack has a node image without its description, or a description without its image")
    for name in images:
        image = data[name[:-4] + ".bin"]
        try:
            board, build = packer.checked(data[name], image, point)
        except packer.Refused as why:
            raise Refused("the card pack's node images: %s" % why)
        if board not in kinds or card_pack.node_image.card_names(board)[1] != name:
            raise Refused("the card pack's %s is for board %d, which has no pack of its own or another file name" % (name, board))
        image_mark(image, kinds[board], commit)
        if node_mark(image, kinds[board]) != (build, board):
            raise Refused("the card pack's node image for the %s is not the build its description names" % kinds[board])
    # One signing: a second signing of the same images gives other descriptions and another file for the flash.
    if nodes is not None and images and (listed.get("flash") or {}).get("sha256") != hashlib.sha256(nodes).hexdigest():
        raise Refused("the card pack and the node images for the flash (--nodes) are not of one signing: use the file made beside this pack")
    first = [n for n in (card_pack.NOTICE, card_pack.NAMES) if n in data]
    order = first + sorted(n for n in data if n not in first and n != card_pack.MANIFEST) + [card_pack.MANIFEST]
    keep = ("what", "board", "build", "prefixes")
    said = {"pack": listed["name"], "version": listed.get("version"), "made": listed.get("made"), "folder": CARD_FOLDER,
            "files": [{"file": name, "bytes": len(data[name]), "sha256": hashlib.sha256(data[name]).hexdigest(),
                       **{k: entries[name][k] for k in keep if k in entries[name]}} for name in order]}
    return said, [(name, data[name]) for name in order]


def assemble(out, kind, build_dir, commit, home=None, now=None, nodes=None, bench=False, key_header=None, card=None):
    home = (home or os.path.expanduser("~")).encode()
    read = lambda name: open(os.path.join(build_dir, name), "rb").read()
    bootloader, table_raw, firmware = (read(name) for name in BUILD_FILES.get(kind, ("bootloader.bin", "partitions.bin", "firmware.bin")))
    if nodes is not None and kind != "handheld":
        raise Refused("only a handheld carries node images")
    has_part = any(p["label"] == NODES_PART and p["type"] == NODES_TYPE for p in parse_table(table_raw))
    if kind == "handheld" and has_part and nodes is None and not bench:
        raise Refused("this handheld's table has a part for the node images: name the file with --nodes (or say --bench)")
    for name, data in (("bootloader.bin", bootloader), ("partitions.bin", table_raw), ("firmware.bin", firmware)) + (((NODES_FILE, nodes),) if nodes is not None else ()):
        if home in data:
            raise Refused("%s contains this computer's home folder path; rebuild with -ffile-prefix-map" % name)
    # Every program says what it is and which commit it came from: a node program built before the
    # last commit was once packed under the new commit's name.
    if kind == MANAGER:
        manager_layout(table_raw)
        extra = {"build": board_mark(firmware, commit), "board": MANAGER_BOARD}
    else:
        extra = {"build": image_mark(firmware, kind, commit)}
    if kind == MANAGER:
        pass
    elif kind == "handheld":
        check_stamp(firmware, commit)
    else:
        extra["nodeBuild"], extra["nodeBoard"] = node_mark(firmware, kind)
    if nodes is not None:
        extra["nodeImages"] = node_images(nodes, commit, key_header)
    if card is not None and kind not in CARD_KINDS:
        raise Refused("only a handheld has a card")
    carried = []
    if card is not None:
        extra["card"], carried = card_files(card, commit, nodes, bench, home, key_header)
    pieces, nvs, _ = plan_pieces(bootloader, table_raw, firmware, FLASH_BYTES[kind], nodes)
    os.makedirs(out, exist_ok=True)
    for name in SITE_FILES:
        shutil.copyfile(os.path.join(HERE, name), os.path.join(out, name))
    os.makedirs(os.path.join(out, "maps"), exist_ok=True)
    for name in MAPS_FILES:
        shutil.copyfile(os.path.join(ROOT, "web", "maps", name), os.path.join(out, "maps", name))
    shutil.copytree(os.path.join(HERE, "vendor"), os.path.join(out, "vendor"), dirs_exist_ok=True)
    # The connect and catch steps are the ESP32-C5-BSP web doctor's (MIT): its notice goes with the page.
    shutil.copyfile(os.path.join(ROOT, "licenses", "ESP32-C5-BSP.txt"), os.path.join(out, "vendor", "LICENSE-ESP32-C5-BSP"))
    # The images hold the LGPL Arduino core and other people's code: the credits and every licence's text
    # go with each copy of the page, as the page itself says.
    shutil.copyfile(os.path.join(ROOT, "CREDITS.md"), os.path.join(out, "CREDITS.md"))
    shutil.copyfile(os.path.join(ROOT, "LICENSE"), os.path.join(out, "LICENSE"))
    shutil.copyfile(os.path.join(ROOT, "DISCLAIMER.md"), os.path.join(out, "DISCLAIMER.md"))
    shutil.copytree(os.path.join(ROOT, "licenses"), os.path.join(out, "licenses"), dirs_exist_ok=True)
    folder = os.path.join(out, "packs", kind)
    os.makedirs(folder, exist_ok=True)
    if nodes is None and os.path.exists(os.path.join(folder, NODES_FILE)):
        os.remove(os.path.join(folder, NODES_FILE))          # Left by an earlier run: not part of this pack.
    # The card's files beside the pack, for the page's card step. Without --card none, and none left from before.
    shutil.rmtree(os.path.join(folder, CARD_FOLDER), ignore_errors=True)
    if carried:
        os.makedirs(os.path.join(folder, CARD_FOLDER))
    for name, data in carried:
        with open(os.path.join(folder, CARD_FOLDER, name), "wb") as piece:
            piece.write(data)
    listed = []
    for name, offset, data in pieces:
        with open(os.path.join(folder, name), "wb") as piece:
            piece.write(data)
        listed.append({"file": name, "offset": offset, "bytes": len(data),
                       "sha256": hashlib.sha256(data).hexdigest(), "md5": hashlib.md5(data).hexdigest()})
    # When this pack was put together, in seconds since 1970: a folder nobody assembled again is the old pack.
    plan = {"chip": CHIP.get(kind, "esp32c5"), "kind": kind, "commit": commit, "assembledAt": int(time.time() if now is None else now),
            "flashBytes": FLASH_BYTES[kind], "parts": listed,
            "nvs": {"offset": nvs["offset"], "size": nvs["size"]} if nvs else None, **extra}
    with open(os.path.join(folder, "plan.json"), "w") as said:
        json.dump(plan, said, indent=2)
        said.write("\n")
    return plan


def write_index(out, bench=False):
    """packs/index.json: every pack now in OUT_DIR, for the page's list, whether this is a bench's folder, and
    which card pack the handhelds' packs carry, if one does."""
    folder = os.path.join(out, "packs")
    kinds = [k for k in FLASH_BYTES if os.path.exists(os.path.join(folder, k, "plan.json"))]
    card = None
    for kind in CARD_KINDS:
        if kind in kinds and card is None:
            with open(os.path.join(folder, kind, "plan.json")) as said:
                card = json.load(said).get("card")
    with open(os.path.join(folder, "index.json"), "w") as said:
        json.dump({"packs": kinds, **({"bench": True} if bench else {}),
                   **({"card": {"pack": card["pack"], "files": len(card["files"]), "bytes": sum(f["bytes"] for f in card["files"])}} if card else {})}, said)
        said.write("\n")
    return kinds


def bench_boards(out, wanted, source=None):
    """A bench's list of boards: in the folder only when asked for, and taken out of it otherwise."""
    there = os.path.join(out, BENCH_BOARDS)
    source = source or os.path.join(HERE, BENCH_BOARDS)
    if wanted:
        if not os.path.exists(source):
            raise Refused("--bench needs %s beside assemble.py" % BENCH_BOARDS)
        shutil.copyfile(source, there)
    elif os.path.exists(there):
        os.remove(there)


def main(argv):
    ask = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ask.add_argument("out")
    for kind in FLASH_BYTES:
        ask.add_argument("--" + kind, help="the %s build folder" % kind)
    ask.add_argument("--nodes", help="the node images for the handheld's own flash, one file (tools/node_pack.py)")
    ask.add_argument("--card", help="a card pack's folder (tools/card_pack.py), for the page to put on a handheld's card through the cable")
    ask.add_argument("--bench", action="store_true", help="add the owner's list of boards, let a handheld go without --nodes, and take a card pack whose notice is not settled or that was made at another commit (never for a release)")
    args = ask.parse_args(argv)
    chosen = [(k, getattr(args, k)) for k in FLASH_BYTES if getattr(args, k)]
    if not chosen:
        sys.exit("name at least one build folder")
    if args.nodes and not args.handheld:
        sys.exit("--nodes goes with --handheld")
    if args.card and not (args.handheld or args.manager43):
        sys.exit("--card goes with --handheld or --manager43")
    try:
        commit = commit_now(ROOT)
        for kind, folder in chosen:
            nodes = open(args.nodes, "rb").read() if args.nodes and kind == "handheld" else None
            plan = assemble(args.out, kind, folder, commit, nodes=nodes, bench=args.bench, card=args.card if kind in CARD_KINDS else None)
            node = " node build %d" % plan["nodeBuild"] if "nodeBuild" in plan else ""
            node += "".join(", node image board %d build %d" % (n["board"], n["build"]) for n in plan.get("nodeImages", []))
            print("%s: %s%s, %d bytes in %d pieces" % (kind, plan["commit"][:7], node, sum(p["bytes"] for p in plan["parts"]), len(plan["parts"])))
            if "card" in plan:
                print("card: %s, %d bytes in %d files" % (plan["card"]["pack"], sum(f["bytes"] for f in plan["card"]["files"]), len(plan["card"]["files"])))
    except Refused as why:
        sys.exit("refused: %s" % why)
    try:
        bench_boards(args.out, args.bench)
    except Refused as why:
        sys.exit("refused: %s" % why)
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
    try:
        import crew_scan                                 # No crew name or code as text in anything published.
    except ImportError:
        crew_scan = None                                 # The scan is not in the public copy.
    for name, data in (crew_scan.blobs(args.out) if crew_scan else ()):
        if crew_scan.found(data, name):
            sys.exit("refused: a crew name or code in %s: %s" % (name, ", ".join(crew_scan.found(data, name))))
    print("packs:", ", ".join(write_index(args.out, args.bench)) + (" (with the bench's boards)" if args.bench else ""))


if __name__ == "__main__":
    main(sys.argv[1:])
