#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Put the Lookout flasher together as a folder a local web server serves.

  python3 web/flasher/assemble.py OUT_DIR [--handheld DIR] [--xiao DIR] [--tdongle DIR] [--bench]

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
SITE_FILES = ("index.html", "app.mjs", "flasher.mjs", "rom.mjs", "md5.mjs")
BENCH_BOARDS = "bench_boards.json"
BOOTLOADER_AT, TABLE_AT = 0x2000, 0x8000
FLASH_BYTES = {"handheld": 16 << 20, "xiao": 8 << 20, "tdongle": 8 << 20}
NODE_BOARD = {"xiao": 1, "tdongle": 2}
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


def plan_pieces(bootloader, table_raw, firmware, flash_bytes):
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


IMAGE_MARK = re.compile(rb"(LOOKOUT|SKINWALKER)-IMAGE kind=([a-z-]{1,20}) build=([0-9A-Za-z.+-]{1,40})\x00")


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


def check_stamp(firmware, commit):
    short = commit[:7].upper().encode()
    if short + b"+\0" in firmware:
        raise Refused("the program was built from a tree with changes not committed (%s+)" % short.decode())
    if short + b"\0" not in firmware:
        raise Refused("the program does not carry the stamp of %s, the commit checked out now: build it again" % short.decode())


def assemble(out, kind, build_dir, commit, home=None, now=None):
    home = (home or os.path.expanduser("~")).encode()
    read = lambda name: open(os.path.join(build_dir, name), "rb").read()
    bootloader, table_raw, firmware = read("bootloader.bin"), read("partitions.bin"), read("firmware.bin")
    for name, data in (("bootloader.bin", bootloader), ("partitions.bin", table_raw), ("firmware.bin", firmware)):
        if home in data:
            raise Refused("%s contains this computer's home folder path; rebuild with -ffile-prefix-map" % name)
    # Every program says what it is and which commit it came from: a node program built before the
    # last commit was once packed under the new commit's name.
    extra = {"build": image_mark(firmware, kind, commit)}
    if kind == "handheld":
        check_stamp(firmware, commit)
    else:
        extra["nodeBuild"], extra["nodeBoard"] = node_mark(firmware, kind)
    pieces, nvs, _ = plan_pieces(bootloader, table_raw, firmware, FLASH_BYTES[kind])
    os.makedirs(out, exist_ok=True)
    for name in SITE_FILES:
        shutil.copyfile(os.path.join(HERE, name), os.path.join(out, name))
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
    listed = []
    for name, offset, data in pieces:
        with open(os.path.join(folder, name), "wb") as piece:
            piece.write(data)
        listed.append({"file": name, "offset": offset, "bytes": len(data),
                       "sha256": hashlib.sha256(data).hexdigest(), "md5": hashlib.md5(data).hexdigest()})
    # When this pack was put together, in seconds since 1970: a folder nobody assembled again is the old pack.
    plan = {"chip": "esp32c5", "kind": kind, "commit": commit, "assembledAt": int(time.time() if now is None else now),
            "flashBytes": FLASH_BYTES[kind], "parts": listed,
            "nvs": {"offset": nvs["offset"], "size": nvs["size"]} if nvs else None, **extra}
    with open(os.path.join(folder, "plan.json"), "w") as said:
        json.dump(plan, said, indent=2)
        said.write("\n")
    return plan


def write_index(out, bench=False):
    """packs/index.json: every pack now in OUT_DIR, for the page's list, and whether this is a bench's folder."""
    folder = os.path.join(out, "packs")
    kinds = [k for k in FLASH_BYTES if os.path.exists(os.path.join(folder, k, "plan.json"))]
    with open(os.path.join(folder, "index.json"), "w") as said:
        json.dump({"packs": kinds, **({"bench": True} if bench else {})}, said)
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
    ask.add_argument("--bench", action="store_true", help="add the owner's list of boards (never for a release)")
    args = ask.parse_args(argv)
    chosen = [(k, getattr(args, k)) for k in FLASH_BYTES if getattr(args, k)]
    if not chosen:
        sys.exit("name at least one build folder")
    try:
        commit = commit_now(ROOT)
        for kind, folder in chosen:
            plan = assemble(args.out, kind, folder, commit)
            node = " node build %d" % plan["nodeBuild"] if "nodeBuild" in plan else ""
            print("%s: %s%s, %d bytes in 4 pieces" % (kind, plan["commit"][:7], node, sum(p["bytes"] for p in plan["parts"])))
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
