#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Host tests for web/flasher/assemble.py. Run: python3 web/flasher/test/assemble_test.py"""
import re, hashlib, json, os, struct, subprocess, sys, tempfile, unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import assemble as A

COMMIT = "98bf8d6" + "0" * 33


def entry(label, kind, sub, offset, size):
    return b"\xAA\x50" + struct.pack("<BBII", kind, sub, offset, size) + label.encode().ljust(16, b"\0") + b"\0" * 4


def table(app_size=0x600000):
    return (entry("nvs", 1, 2, 0x9000, 0x5000) + entry("otadata", 1, 0, 0xE000, 0x2000) +
            entry("app0", 0, 0x10, 0x10000, app_size) + entry("app1", 0, 0x11, 0x610000, 0x600000)).ljust(0xC00, b"\xFF")


def program(stamp=b"98BF8D6\0", extra=b"", mark=b"LOOKOUT-IMAGE kind=handheld build=0.1.0-98BF8D6\0"):
    return b"\xE9" + b"\0" * 63 + mark + stamp + extra + b"\0" * 64


def manager_table(second=0x600000):
    return (entry("nvs", 1, 2, 0x9000, 0x6000) + entry("phy_init", 1, 1, 0xF000, 0x1000) + entry("ota_0", 0, 0x10, 0x10000, 0x5F0000) +
            entry("ota_1", 0, 0x11, second, 0x5F0000) + entry("otadata", 1, 0, 0xBF0000, 0x2000)).ljust(0xC00, b"\xFF")


def manager_program(mark=b"LOOKOUT-BOARD-IMAGE board=1 build=0.3.0-98BF8D6\0", extra=b""):
    return b"\xE9" + b"\0" * 63 + mark + extra + b"\0" * 64


class Manager43(unittest.TestCase):
    """The 4.3" ESP32-S31 board's pack: the four pieces that move it to the table with two places for its program."""
    def build(self, bootloader=b"\xE9" + b"\0" * 99, tbl=None, firmware=None):
        folder = tempfile.mkdtemp()
        for name, data in zip(A.BUILD_FILES["manager43"], (bootloader, tbl or manager_table(), firmware or manager_program())):
            os.makedirs(os.path.dirname(os.path.join(folder, name)), exist_ok=True)
            with open(os.path.join(folder, name), "wb") as f:
                f.write(data)
        return folder

    def test_the_four_pieces_for_the_layout_with_two_places(self):
        out = tempfile.mkdtemp()
        plan = A.assemble(out, "manager43", self.build(), COMMIT, home="/nowhere-home", now=1797058140)
        self.assertEqual((plan["chip"], plan["kind"], plan["commit"], plan["flashBytes"]), ("esp32s31", "manager43", COMMIT, 16 << 20))
        self.assertEqual((plan["build"], plan["board"]), ("0.3.0-98BF8D6", 1))
        self.assertEqual([(p["file"], p["offset"]) for p in plan["parts"]],
                         [("bootloader.bin", 0x2000), ("partitions.bin", 0x8000), ("otadata.bin", 0xBF0000), ("firmware.bin", 0x10000)])
        self.assertEqual(plan["nvs"], {"offset": 0x9000, "size": 0x6000})                # Named, and never written.
        folder = os.path.join(out, "packs", "manager43")
        self.assertEqual(json.load(open(os.path.join(folder, "plan.json"))), plan)
        for p in plan["parts"]:
            data = open(os.path.join(folder, p["file"]), "rb").read()
            self.assertEqual((len(data), hashlib.sha256(data).hexdigest(), hashlib.md5(data).hexdigest()), (p["bytes"], p["sha256"], p["md5"]))
        self.assertEqual(open(os.path.join(folder, "otadata.bin"), "rb").read(), b"\xFF" * 0x2000)   # Blank: the first place starts.
        self.assertEqual(open(os.path.join(folder, "firmware.bin"), "rb").read(), manager_program())
        self.assertNotIn("nodeBuild", plan)
        self.assertNotIn("card", plan)
        # The folder's list names it beside any other pack; nothing of a key or a signature is in the pack.
        A.assemble(out, "handheld", Assemble().build(), COMMIT, home="/nowhere-home")
        self.assertEqual(A.write_index(out), ["handheld", "manager43"])
        self.assertEqual(sorted(os.listdir(folder)), ["bootloader.bin", "firmware.bin", "otadata.bin", "partitions.bin", "plan.json"])

    def test_the_tracked_table_is_the_layout_the_pack_takes(self):
        # partitions_ota.csv as tracked, read here as the build's table would carry it. A copy of the repository
        # without that board's firmware has no table to compare.
        tracked = os.path.join(A.ROOT, "firmware", "s31_43c_manager", "partitions_ota.csv")
        if not os.path.exists(tracked):
            self.skipTest("the 4.3 inch board's firmware is not in this copy")
        rows = []
        for line in open(tracked):
            line = line.split("#")[0].strip()
            if line:
                name, kind, sub, offset, size = (x.strip() for x in line.split(","))
                rows.append((name, {"app": 0, "data": 1}[kind], {"nvs": 2, "phy": 1, "ota_0": 0x10, "ota_1": 0x11, "ota": 0}[sub], int(offset, 16), int(size, 16)))
        self.assertEqual(tuple(rows), A.MANAGER_LAYOUT)

    def test_refused(self):
        refuse = lambda why, **build: self.assertRaisesRegex(A.Refused, why, A.assemble, tempfile.mkdtemp(), "manager43", self.build(**build), COMMIT, home="/hm/someone")
        # The table from before (one place, no start-up choice), and one with a place moved.
        before = (entry("nvs", 1, 2, 0x9000, 0x6000) + entry("phy_init", 1, 1, 0xF000, 0x1000) + entry("factory", 0, 0, 0x10000, 0x600000)).ljust(0xC00, b"\xFF")
        refuse("not the one with two places", tbl=before)
        refuse("not the one with two places", tbl=manager_table(second=0x610000))
        refuse("not the one with two places", tbl=table())                               # A handheld's.
        # The program: no mark (built without -DS31_OTA=1), another board's, a tree with changes, another commit, a handheld's.
        refuse("no single LOOKOUT-BOARD-IMAGE mark", firmware=manager_program(mark=b""))
        refuse("no single LOOKOUT-BOARD-IMAGE mark", firmware=program())
        refuse("no single LOOKOUT-BOARD-IMAGE mark", firmware=manager_program(extra=b"LOOKOUT-BOARD-IMAGE board=1 build=0.3.1-98BF8D6\0"))
        refuse("marked for board 2", firmware=manager_program(b"LOOKOUT-BOARD-IMAGE board=2 build=0.3.0-98BF8D6\0"))
        refuse("changes not committed", firmware=manager_program(b"LOOKOUT-BOARD-IMAGE board=1 build=0.3.0-98BF8D6+\0"))
        refuse("build 0.3.0-ABDBD23, not 98BF8D6", firmware=manager_program(b"LOOKOUT-BOARD-IMAGE board=1 build=0.3.0-ABDBD23\0"))
        refuse("build UNKNOWN", firmware=manager_program(b"LOOKOUT-BOARD-IMAGE board=1 build=UNKNOWN\0"))
        refuse("home folder", firmware=manager_program(extra=b"/hm/someone/x.c"))
        refuse("not an image", bootloader=b"\x00" * 100)
        refuse("runs into the table", bootloader=b"\xE9" + b"\0" * 0x6000)
        refuse("does not fit its slot", firmware=manager_program(extra=b"\0" * 0x5F0000))
        # Node images are the 3.5" handheld's; a card pack goes with either, and must be one.
        self.assertRaisesRegex(A.Refused, "only a handheld carries node images", A.assemble, tempfile.mkdtemp(), "manager43", self.build(), COMMIT, home="/x", nodes=b"\0" * 8)
        self.assertRaisesRegex(A.Refused, "the card pack: ", A.assemble, tempfile.mkdtemp(), "manager43", self.build(), COMMIT, home="/x", card="/nowhere")

    def test_the_page_offers_it(self):
        with open(os.path.join(A.HERE, "flasher.mjs")) as page:
            kinds = re.search(r"export const KINDS = \[([^\]]*)\]", page.read()).group(1)
        self.assertEqual(sorted(re.findall(r"'(\w+)'", kinds)), sorted(A.FLASH_BYTES))


class Zero(unittest.TestCase):
    """The ESP32-S31-Zero node's pack, on the table as tracked, read by the page's own checks."""
    def table(self):
        kinds, rows = {"app": 0, "data": 1}, b""
        for line in open(os.path.join(A.ROOT, "firmware", "s31_zero_node", "partitions.csv")):
            line = line.split("#")[0].strip()
            if line:
                name, kind, sub, offset, size = (x.strip() for x in line.split(",")[:5])
                rows += entry(name, kinds[kind], {"nvs": 2, "ota": 0, "ota_0": 0x10, "ota_1": 0x11}[sub], int(offset, 16), int(size, 16))
        return rows.ljust(0xC00, b"\xFF")

    def build(self, firmware):
        folder = tempfile.mkdtemp()
        for name, data in zip(A.BUILD_FILES["s31zero"], (b"\xE9" + b"\0" * 99, self.table(), firmware)):
            os.makedirs(os.path.dirname(os.path.join(folder, name)), exist_ok=True)
            with open(os.path.join(folder, name), "wb") as f:
                f.write(data)
        return folder

    def test_the_page_takes_it(self):
        out = tempfile.mkdtemp()
        plan = A.assemble(out, "s31zero", self.build(whole(node_program(3110, 3))), COMMIT, home="/nowhere-home")
        self.assertEqual((plan["chip"], plan["flashBytes"], plan["nodeBuild"], plan["nodeBoard"]), ("esp32s31", 32 << 20, 3110, 3))
        script = ("import * as F from %s; import { readFileSync as read } from 'node:fs'; const at = %s;"
                  "const plan = F.validatePlan(JSON.parse(read(at + '/plan.json', 'utf8')));"
                  "for (const p of plan.parts) p.data = new Uint8Array(read(at + '/' + p.file)); F.checkPieces(plan);"
                  % (json.dumps("file://" + os.path.join(A.HERE, "flasher.mjs")), json.dumps(os.path.join(out, "packs", "s31zero"))))
        said = subprocess.run(["node", "--input-type=module", "-e", script], capture_output=True, text=True)
        self.assertEqual(said.returncode, 0, said.stderr)

    def test_refused(self):
        refuse = lambda why, firmware: self.assertRaisesRegex(A.Refused, why, A.assemble, tempfile.mkdtemp(), "s31zero", self.build(firmware), COMMIT, home="/x")
        refuse("xiao", whole(node_program(3110, 3, kind=b"xiao")))
        refuse("board", whole(node_program(3110, 1, kind=b"s31zero")))
        refuse("not committed", whole(node_program(3110, 3, commit=b"98BF8D6+")))


class Assemble(unittest.TestCase):
    def build(self, bootloader=b"\xE9" + b"\0" * 99, tbl=None, firmware=None):
        folder = tempfile.mkdtemp()
        for name, data in (("bootloader.bin", bootloader), ("partitions.bin", tbl or table()), ("firmware.bin", firmware or program())):
            with open(os.path.join(folder, name), "wb") as f:
                f.write(data)
        return folder

    def test_a_good_build_makes_a_plan(self):
        out = tempfile.mkdtemp()
        plan = A.assemble(out, "handheld", self.build(), COMMIT, home="/nowhere-home", now=1797058140.9)
        self.assertEqual((plan["commit"], plan["assembledAt"]), (COMMIT, 1797058140))
        self.assertEqual([p["file"] for p in plan["parts"]], ["bootloader.bin", "partitions.bin", "otadata.bin", "firmware.bin"])
        self.assertEqual([p["offset"] for p in plan["parts"]], [0x2000, 0x8000, 0xE000, 0x10000])
        self.assertEqual(plan["nvs"], {"offset": 0x9000, "size": 0x5000})
        said = json.load(open(os.path.join(out, "packs", "handheld", "plan.json")))
        self.assertEqual(said, plan)
        ota = open(os.path.join(out, "packs", "handheld", "otadata.bin"), "rb").read()
        self.assertEqual(ota, b"\xFF" * 0x2000)
        self.assertEqual(plan["parts"][2]["md5"], hashlib.md5(ota).hexdigest())
        for name in A.SITE_FILES:
            self.assertTrue(os.path.exists(os.path.join(out, name)), name)
        # The map maker beside it: every file it asks for is there, and each page leads to the other.
        here = set(os.listdir(os.path.join(out, "maps")))
        self.assertEqual(here, set(A.MAPS_FILES))
        for name in here:
            with open(os.path.join(out, "maps", name)) as f:
                text = f.read()
            self.assertLessEqual(set(re.findall(r"'(?:\./)?([a-z_]+\.mjs)'", text)), here, name)
        with open(os.path.join(out, "index.html")) as f, open(os.path.join(out, "maps", "index.html")) as g:
            self.assertTrue('href="maps/"' in f.read() and 'href="../"' in g.read())
        self.assertIn("MIT", open(os.path.join(out, "vendor", "LICENSE-ESP32-C5-BSP")).read())

    def test_a_release_folder_names_none_of_the_owners_boards(self):
        out = tempfile.mkdtemp()
        A.assemble(out, "handheld", self.build(), COMMIT, home="/nowhere-home")
        bench = os.path.join(tempfile.mkdtemp(), A.BENCH_BOARDS)
        with open(bench, "w") as f:
            json.dump({"aa:bb:cc": ["handheld", "a made-up handheld"]}, f)
        A.bench_boards(out, True, bench)
        self.assertTrue(os.path.exists(os.path.join(out, A.BENCH_BOARDS)))
        A.bench_boards(out, False, bench)                # A release made over a bench folder loses the list.
        self.assertFalse(os.path.exists(os.path.join(out, A.BENCH_BOARDS)))
        self.assertRaises(A.Refused, A.bench_boards, out, True, bench + ".none")
        # No page file names any board: nothing shaped like an address's tail but the made-up example.
        tail = re.compile(r"(?<![0-9a-f:])(?:[0-9a-f]{2}[:-]){2}[0-9a-f]{2}(?![0-9a-f:])")
        for name in A.SITE_FILES:
            page = open(os.path.join(out, name), encoding="utf-8").read().lower()
            self.assertEqual(set(tail.findall(page)) - {"aa:bb:cc"}, set(), name)

    def test_a_plan_says_when_it_was_put_together(self):
        import time
        before = int(time.time())
        plan = A.assemble(tempfile.mkdtemp(), "handheld", self.build(), COMMIT, home="/x")
        self.assertIsInstance(plan["assembledAt"], int)
        self.assertTrue(before <= plan["assembledAt"] <= int(time.time()) + 1)

    def test_home_path_is_refused(self):
        with self.assertRaisesRegex(A.Refused, "home folder"):
            A.assemble(tempfile.mkdtemp(), "handheld", self.build(firmware=program(extra=b"/hm/someone/x.c")), COMMIT, home="/hm/someone")

    def test_wrong_or_dirty_stamp_is_refused(self):
        with self.assertRaisesRegex(A.Refused, "not committed"):
            A.assemble(tempfile.mkdtemp(), "handheld", self.build(firmware=program(b"98BF8D6+\0")), COMMIT, home="/x")
        with self.assertRaisesRegex(A.Refused, "build 0.1.0-ABDBD23, not 98BF8D6"):
            A.assemble(tempfile.mkdtemp(), "handheld", self.build(firmware=program(b"ABDBD23\0", mark=b"LOOKOUT-IMAGE kind=handheld build=0.1.0-ABDBD23\0")), COMMIT, home="/x")

    def test_a_program_too_large_for_its_slot_is_refused(self):
        with self.assertRaisesRegex(A.Refused, "fit"):
            A.assemble(tempfile.mkdtemp(), "handheld", self.build(tbl=table(app_size=0x10)), COMMIT, home="/x")

    def test_no_otadata_is_refused(self):
        tbl = (entry("nvs", 1, 2, 0x9000, 0x5000) + entry("app0", 0, 0x10, 0x10000, 0x600000)).ljust(0xC00, b"\xFF")
        with self.assertRaisesRegex(A.Refused, "otadata"):
            A.assemble(tempfile.mkdtemp(), "handheld", self.build(tbl=tbl), COMMIT, home="/x")

    def test_a_piece_into_nvs_is_refused(self):
        tbl = (entry("nvs", 1, 2, 0xD000, 0x2000) + entry("otadata", 1, 0, 0xE000, 0x2000) +
               entry("app0", 0, 0x10, 0x10000, 0x600000)).ljust(0xC00, b"\xFF")
        with self.assertRaisesRegex(A.Refused, "saved settings"):
            A.plan_pieces(b"\xE9" * 100, tbl, program(), 16 << 20)

    def test_a_bootloader_into_the_table_is_refused(self):
        with self.assertRaisesRegex(A.Refused, "runs into"):
            A.plan_pieces(b"\xE9" * 0x6001, table(), program(), 16 << 20)


class Nodes(unittest.TestCase):
    def build(self, firmware, tbl=None):
        folder = tempfile.mkdtemp()
        for name, data in (("bootloader.bin", b"\xE9" + b"\0" * 99), ("partitions.bin", tbl or node_table()), ("firmware.bin", firmware)):
            with open(os.path.join(folder, name), "wb") as f:
                f.write(data)
        return folder

    def test_a_xiao_pack_carries_its_build_and_board(self):
        out = tempfile.mkdtemp()
        plan = A.assemble(out, "xiao", self.build(node_program(12, 1)), COMMIT, home="/x")
        self.assertEqual((plan["nodeBuild"], plan["nodeBoard"], plan["flashBytes"]), (12, 1, 8 << 20))
        self.assertEqual([p["offset"] for p in plan["parts"]], [0x2000, 0x8000, 0xE000, 0x10000])
        self.assertEqual(A.write_index(out), ["xiao"])
        self.assertEqual(json.load(open(os.path.join(out, "packs", "index.json"))), {"packs": ["xiao"]})

    def test_a_node_image_for_the_other_board_is_refused(self):
        with self.assertRaisesRegex(A.Refused, "board 2"):
            A.assemble(tempfile.mkdtemp(), "xiao", self.build(node_program(12, 2, kind=b"xiao")), COMMIT, home="/x")
        with self.assertRaisesRegex(A.Refused, "marked for the tdongle, not the xiao"):
            A.assemble(tempfile.mkdtemp(), "xiao", self.build(node_program(12, 2)), COMMIT, home="/x")
        self.assertEqual(A.assemble(tempfile.mkdtemp(), "tdongle", self.build(node_program(12, 2)), COMMIT, home="/x")["nodeBoard"], 2)

    def test_a_node_image_without_its_mark_is_refused(self):
        with self.assertRaisesRegex(A.Refused, "mark"):
            A.assemble(tempfile.mkdtemp(), "xiao", self.build(program()), COMMIT, home="/x")

    def test_a_node_program_from_an_earlier_commit_is_refused(self):
        # Node programs built at one commit, packed under the next commit's name.
        with self.assertRaisesRegex(A.Refused, "build 0.1.0-DE78F65, not 98BF8D6"):
            A.assemble(tempfile.mkdtemp(), "xiao", self.build(node_program(12, 1, commit=b"DE78F65")), COMMIT, home="/x")
        with self.assertRaisesRegex(A.Refused, "not committed"):
            A.assemble(tempfile.mkdtemp(), "xiao", self.build(node_program(12, 1, commit=b"98BF8D6+")), COMMIT, home="/x")
        self.assertEqual(A.assemble(tempfile.mkdtemp(), "xiao", self.build(node_program(12, 1)), COMMIT, home="/x")["build"], "0.1.0-98BF8D6")
        lettered = b"\xE9" + b"B" * 63 + node_program(12, 1)[64:]          # A letter just before the mark, as a real image had.
        self.assertEqual(A.assemble(tempfile.mkdtemp(), "xiao", self.build(lettered), COMMIT, home="/x")["build"], "0.1.0-98BF8D6")

    def test_another_product_s_program_is_refused(self):
        with self.assertRaisesRegex(A.Refused, "Skinwalker program, not Lookout's"):
            A.assemble(tempfile.mkdtemp(), "xiao", self.build(node_program(12, 1, product=b"SKINWALKER")), COMMIT, home="/x")
        with self.assertRaisesRegex(A.Refused, "no single LOOKOUT-IMAGE mark"):
            A.assemble(tempfile.mkdtemp(), "handheld", Assemble("build").build(firmware=program(mark=b"")), COMMIT, home="/x")

    def test_a_node_program_too_big_for_eight_megabytes_is_refused(self):
        big = (entry("nvs", 1, 2, 0x9000, 0x5000) + entry("otadata", 1, 0, 0xE000, 0x2000) +
               entry("app0", 0, 0x10, 0x10000, 0x900000)).ljust(0xC00, b"\xFF")
        with self.assertRaisesRegex(A.Refused, "end of the flash"):
            A.plan_pieces(b"\xE9" * 100, big, b"\xE9" + b"\0" * (0x800000), 8 << 20)


def handheld_table(nodes=True):
    """The handheld's own layout, as the page knows it: with the part for the node images, or as it was before."""
    parts = (entry("nvs", 1, 2, 0x9000, 0x5000) + entry("otadata", 1, 0, 0xE000, 0x2000) + entry("app0", 0, 0x10, 0x10000, 0x600000) +
             entry("app1", 0, 0x11, 0x610000, 0x600000) + entry("coredump", 1, 3, 0xC10000, 0x10000))
    return (parts + (entry("nodes", 0x40, 0, 0xC20000, 0x3E0000) if nodes else b"") + b"\xEB\xEB").ljust(0xC00, b"\xFF")


class NodeImages(unittest.TestCase):
    """A handheld's fifth piece: the nodes' signed images in one file, made here with a key made for the test."""
    @classmethod
    def setUpClass(cls):
        sys.dont_write_bytecode = True
        sys.path.insert(0, os.path.join(A.ROOT, "tools"))
        import node_image, node_pack
        cls.signer, cls.packer = node_image, node_pack
        cls.keys = tempfile.mkdtemp()
        cls.header, cls.other_header = (os.path.join(cls.keys, n) for n in ("key.h", "other.h"))
        cls.key, cls.other_key = (os.path.join(cls.keys, n) for n in ("key.pem", "other.pem"))
        for key, header in ((cls.key, cls.header), (cls.other_key, cls.other_header)):
            node_image.make_key(key)
            with open(header, "w") as f:
                f.write(node_image.header_text(node_image.public_point(key)))

    def nodes(self, images=None, key=None):
        images = images if images is not None else [whole(node_program(21, 1)), whole(node_program(21, 2))]
        pairs = [(self.signer.sign(image, key or self.key)[2].encode(), image) for image in images]
        return self.packer.pack(pairs, self.packer.public_point(self.other_header if key else self.header), 0x3E0000)[0]

    def build(self, tbl):
        return Assemble("build").build(tbl=tbl)

    def assemble(self, nodes, tbl=None, kind="handheld", home="/nowhere-home"):
        out = tempfile.mkdtemp()
        folder = Nodes("build").build(whole(node_program(21, 1))) if kind == "xiao" else self.build(tbl or handheld_table())
        return out, A.assemble(out, kind, folder, COMMIT, home=home, nodes=nodes, key_header=self.header)

    def test_a_handheld_pack_carries_the_node_images_as_a_fifth_piece(self):
        nodes = self.nodes()
        out, plan = self.assemble(nodes)
        self.assertEqual([p["file"] for p in plan["parts"]], ["bootloader.bin", "partitions.bin", "otadata.bin", "firmware.bin", "nodes.bin"])
        self.assertEqual([p["offset"] for p in plan["parts"]], [0x2000, 0x8000, 0xE000, 0x10000, 0xC20000])
        self.assertEqual(plan["nodeImages"], [{"board": 1, "build": 21, "bytes": len(whole(node_program(21, 1)))},
                                              {"board": 2, "build": 21, "bytes": len(whole(node_program(21, 2)))}])
        folder = os.path.join(out, "packs", "handheld")
        self.assertEqual(open(os.path.join(folder, "nodes.bin"), "rb").read(), nodes)
        self.assertEqual((plan["parts"][4]["bytes"], plan["parts"][4]["sha256"]), (len(nodes), hashlib.sha256(nodes).hexdigest()))
        self.assertEqual(json.load(open(os.path.join(folder, "plan.json"))), plan)
        # The page's own checks take the folder as it was written, and read the same images out of the file.
        script = ("import * as F from %s; import { readFileSync as read } from 'node:fs'; const at = %s;"
                  "const plan = F.validatePlan(JSON.parse(read(at + '/plan.json', 'utf8')));"
                  "for (const p of plan.parts) p.data = new Uint8Array(read(at + '/' + p.file));"
                  "F.checkPieces(plan); console.log(JSON.stringify(F.nodeImages(plan.parts[4].data).map(n => [n.board, n.build, n.bytes])));"
                  % (json.dumps("file://" + os.path.join(A.HERE, "flasher.mjs")), json.dumps(folder)))
        said = subprocess.run(["node", "--input-type=module", "-e", script], capture_output=True, text=True)
        self.assertEqual(said.returncode, 0, said.stderr)
        self.assertEqual(json.loads(said.stdout), [[n["board"], n["build"], n["bytes"]] for n in plan["nodeImages"]])

    def test_a_handheld_with_the_part_is_not_packed_without_the_images_but_for_a_bench(self):
        with self.assertRaisesRegex(A.Refused, "--nodes"):
            self.assemble(None)
        out, plan = self.assemble(self.nodes())
        self.assertTrue(os.path.exists(os.path.join(out, "packs", "handheld", "nodes.bin")))
        # A bench's folder goes without, in four pieces, and the file an earlier run left there is taken away.
        plan = A.assemble(out, "handheld", self.build(handheld_table()), COMMIT, home="/nowhere-home", bench=True)
        self.assertEqual(len(plan["parts"]), 4)
        self.assertNotIn("nodeImages", plan)
        self.assertFalse(os.path.exists(os.path.join(out, "packs", "handheld", "nodes.bin")))

    def test_a_handheld_on_the_table_from_before_is_packed_as_before(self):
        out, plan = self.assemble(None, tbl=handheld_table(nodes=False))
        self.assertEqual([p["file"] for p in plan["parts"]], ["bootloader.bin", "partitions.bin", "otadata.bin", "firmware.bin"])
        with self.assertRaisesRegex(A.Refused, "no part for the node images"):
            self.assemble(self.nodes(), tbl=handheld_table(nodes=False))

    def test_node_images_that_are_not_this_release_s_are_refused(self):
        refused = lambda why, nodes, **more: self.assertRaisesRegex(A.Refused, why, self.assemble, nodes, **more)
        refused("only a handheld", self.nodes(), kind="xiao")
        refused("not signed by the key", self.nodes(key=self.other_key))
        refused("build 0.1.0-DE78F65, not 98BF8D6", self.nodes([whole(node_program(21, 1, commit=b"DE78F65"))]))
        refused("not committed", self.nodes([whole(node_program(21, 1, commit=b"98BF8D6+"))]))
        refused("Skinwalker program", self.nodes([whole(node_program(21, 1, product=b"SKINWALKER"))]))
        refused("marked for the tdongle, not the xiao", self.nodes([whole(node_program(21, 1, kind=b"tdongle"))]))
        refused("board 4, which has no pack of its own", self.nodes([whole(node_program(21, 4, kind=b"xiao"))]))
        changed = bytearray(self.nodes()); changed[4096 + 100] ^= 1                  # A byte of the first image.
        refused("the node images: the image for board 1 is not the one its description says", bytes(changed))
        refused("the node images: not a", self.nodes()[:-16])
        refused("nodes.bin contains this computer's home folder", self.nodes([whole(node_program(21, 1), b"/hm/someone/x.c")]), home="/hm/someone")
        # A file whose length is not whole words does not go to the page, which writes whole words.
        with self.assertRaisesRegex(A.Refused, "do not fit"):
            A.plan_pieces(b"\xE9" * 100, handheld_table(), program(), 16 << 20, b"\0" * 4098)
        with self.assertRaisesRegex(A.Refused, "do not fit"):
            A.plan_pieces(b"\xE9" * 100, handheld_table(), program(), 16 << 20, b"\0" * (0x3E0000 + 4))


class CardFiles(unittest.TestCase):
    """A card pack beside a handheld's pack: made here by the pack tool's own code, from made-up images and
    names and a key made for the test."""
    NAMES = ["vendors_notice.txt", "vendors.bin", "lookout_node_1.bin", "lookout_node_1.upd", "lookout_node_2.bin", "lookout_node_2.upd", "lookout_card.json"]

    @classmethod
    def setUpClass(cls):
        NodeImages.setUpClass.__func__(cls)
        import card_pack
        cls.card = card_pack

    def pack(self, images=None, settled=True, source=COMMIT[:7], key=None, header=None, change=None):
        """(the pack's folder, the file for the handheld's flash made with it)."""
        import argparse, pathlib
        work = pathlib.Path(tempfile.mkdtemp())
        folder = work / "lookout-9.9.9-card"
        folder.mkdir()
        paths = []
        for i, image in enumerate(images if images is not None else [whole(node_program(21, 1)), whole(node_program(21, 2))]):
            paths.append(work / ("image%d.bin" % i))
            paths[-1].write_bytes(image)
        names = b"LOV1" + struct.pack("<I", 3) + b"\0" * (46 * 3)
        facts = {"from": "made up", "date": "2026-01-01", "date_is": "made up", "prefixes": 3}
        point = self.card.node_pack.public_point(header or self.header)
        nodes = self.card.fill(argparse.Namespace(key=pathlib.Path(key or self.key), partial=True), folder, folder.name, "2026-01-01", point, paths, names, facts)[2]
        notice = (folder / "vendors_notice.txt").read_bytes()
        self.assertNotIn(self.card.UNSETTLED.encode(), notice)       # As the tool writes it today: nothing waits for the owner.
        edits = {} if settled else {"vendors_notice.txt": notice + self.card.UNSETTLED.encode() + b": a question made up for this test\n"}
        self.relist(folder, {**edits, **(change or {})}, source=source)
        return folder, nodes

    def relist(self, folder, files, **top):
        """Change files of a pack and have its list say so, as a pack made that way would."""
        listed = json.loads((folder / "lookout_card.json").read_text())
        for name, data in files.items():
            (folder / name).write_bytes(data)
            entry = next((f for f in listed["files"] if f["name"] == name), None)
            if entry is None:
                listed["files"].append({"name": name, "what": "added for the test"})
                entry = listed["files"][-1]
            entry["bytes"], entry["sha256"] = len(data), hashlib.sha256(data).hexdigest()
        listed.update(top)
        (folder / "lookout_card.json").write_text(json.dumps(listed, indent=1) + "\n")

    def assemble(self, folder, nodes, out=None, **more):
        out = out or tempfile.mkdtemp()
        more = {"home": "/nowhere-home", "key_header": self.header, "now": 1797058140, **more}
        return out, A.assemble(out, more.pop("kind", "handheld"), more.pop("build", None) or Assemble("build").build(tbl=handheld_table()), COMMIT,
                               nodes=nodes, card=str(folder) if folder else None, **more)

    def test_what_a_handheld_takes_is_what_its_firmware_says(self):
        header = open(os.path.join(A.ROOT, "src", "card_put.h")).read()
        most = {"vendorsMost": 8 << 20, "imageMost": 3264 << 10, "descriptionMost": 1023, "textMost": 64 << 10}
        for name, value in (("vendorsMost", "8u*1024u*1024u"), ("imageMost", "3264u*1024u"), ("descriptionMost", "1023"), ("textMost", "64u*1024u")):
            self.assertIn("%s=%s;" % (name, value), header)
        self.assertEqual({name: most[limit] for name, limit in re.findall(r'\{"([a-z0-9_.]+)",(\w+)\}', header) if not name.startswith("lookout_board_") and name != "lookout_watch.txt"}, A.CARD_MOST)   # The holder's own names: in no pack.

    def test_a_handheld_pack_carries_the_card_files(self):
        folder, nodes = self.pack()
        out, plan = self.assemble(folder, nodes)
        card, there = plan["card"], os.path.join(out, "packs", "handheld", "card")
        self.assertEqual([f["file"] for f in card["files"]], self.NAMES)      # The notice and the names first, the list last.
        self.assertEqual((card["pack"], card["folder"], card["version"], card["made"]), ("lookout-9.9.9-card", "card", self.card.version(), "2026-01-01"))
        self.assertEqual(sorted(os.listdir(there)), sorted(self.NAMES))
        listed = {f["name"]: f for f in json.loads((folder / "lookout_card.json").read_text())["files"]}
        for f in card["files"]:
            data = open(os.path.join(there, f["file"]), "rb").read()
            self.assertEqual(data, (folder / f["file"]).read_bytes(), f["file"])
            self.assertEqual((f["bytes"], f["sha256"]), (len(data), hashlib.sha256(data).hexdigest()), f["file"])
            if f["file"] in listed:                                            # The size and SHA-256 the pack's own list gave.
                self.assertEqual((f["bytes"], f["sha256"]), (listed[f["file"]]["bytes"], listed[f["file"]]["sha256"]), f["file"])
        said = {f["file"]: f for f in card["files"]}
        self.assertEqual((said["lookout_node_2.bin"]["board"], said["lookout_node_2.bin"]["build"], said["vendors.bin"]["prefixes"]), (2, 21, 3))
        self.assertEqual(len(plan["parts"]), 5)
        self.assertEqual(json.load(open(os.path.join(out, "packs", "handheld", "plan.json"))), plan)
        A.write_index(out)
        self.assertEqual(json.load(open(os.path.join(out, "packs", "index.json"))),
                         {"packs": ["handheld"], "card": {"pack": "lookout-9.9.9-card", "files": 7, "bytes": sum(f["bytes"] for f in card["files"])}})
        for name in ("card_put.mjs", "card_step.mjs"):
            self.assertTrue(os.path.exists(os.path.join(out, name)), name)
        # The page's own checks take the folder as it was written: the pieces as before, and the card's files.
        script = ("import * as F from %s; import { cardOf } from %s; import { readFileSync as read } from 'node:fs';"
                  "import { createHash } from 'node:crypto'; const at = %s;"
                  "const plan = F.validatePlan(JSON.parse(read(at + '/plan.json', 'utf8')));"
                  "for (const p of plan.parts) p.data = new Uint8Array(read(at + '/' + p.file));"
                  "F.checkPieces(plan); const card = cardOf(plan);"
                  "for (const f of card.files) { const d = read(at + '/' + card.folder + '/' + f.file);"
                  "  if (d.length !== f.bytes || createHash('sha256').update(d).digest('hex') !== f.sha256) throw Error(f.file); }"
                  "console.log(JSON.stringify(card.files.map(f => f.file)));"
                  % (json.dumps("file://" + os.path.join(A.HERE, "flasher.mjs")), json.dumps("file://" + os.path.join(A.HERE, "card_step.mjs")),
                     json.dumps(os.path.join(out, "packs", "handheld"))))
        ran = subprocess.run(["node", "--input-type=module", "-e", script], capture_output=True, text=True)
        self.assertEqual(ran.returncode, 0, ran.stderr)
        self.assertEqual(json.loads(ran.stdout), self.NAMES)

    def test_both_handhelds_packs_carry_the_same_card_files(self):
        folder, nodes = self.pack()
        out, first = self.assemble(folder, nodes)
        maker = next(c for c in globals().values() if isinstance(c, type) and "test_the_page_offers_it" in vars(c))
        _, second = self.assemble(folder, None, out=out, kind="manager43", build=maker("test_the_page_offers_it").build())
        self.assertEqual(second["card"], first["card"])
        for f in second["card"]["files"]:
            self.assertEqual(open(os.path.join(out, "packs", "manager43", "card", f["file"]), "rb").read(), (folder / f["file"]).read_bytes(), f["file"])
        alone, _ = self.assemble(folder, None, kind="manager43", build=maker("test_the_page_offers_it").build())
        A.write_index(alone)
        said = json.load(open(os.path.join(alone, "packs", "index.json")))
        self.assertEqual((said["packs"], said["card"]["files"]), (["manager43"], 7))

    def test_without_a_card_pack_the_folder_is_as_it_was(self):
        folder, nodes = self.pack()
        build = Assemble("build").build(tbl=handheld_table())
        out, with_card = self.assemble(folder, nodes, build=build)
        self.assertTrue(os.path.isdir(os.path.join(out, "packs", "handheld", "card")))
        _, plain = self.assemble(None, nodes, out=out, build=build)                # Over the same folder: the card's files are taken away.
        self.assertNotIn("card", plain)
        self.assertFalse(os.path.exists(os.path.join(out, "packs", "handheld", "card")))
        A.write_index(out)
        self.assertEqual(json.load(open(os.path.join(out, "packs", "index.json"))), {"packs": ["handheld"]})
        fresh, never = self.assemble(None, nodes, build=build)                     # And the plan is the one a folder that never had any gets.
        self.assertEqual(plain, never)
        self.assertEqual({k: v for k, v in with_card.items() if k != "card"}, plain)
        self.assertEqual(sorted(os.listdir(os.path.join(out, "packs", "handheld"))), sorted(os.listdir(os.path.join(fresh, "packs", "handheld"))))

    def test_a_notice_not_settled_is_refused_but_for_a_bench(self):
        folder, nodes = self.pack(settled=False)
        with self.assertRaisesRegex(A.Refused, "waits for the owner"):
            self.assemble(folder, nodes)
        _, plan = self.assemble(folder, nodes, bench=True)
        self.assertEqual([f["file"] for f in plan["card"]["files"]], self.NAMES)

    def test_a_card_pack_that_is_not_this_release_s_is_refused(self):
        refused = lambda why, folder, nodes, **more: self.assertRaisesRegex(A.Refused, why, self.assemble, folder, nodes, **more)
        folder, nodes = self.pack()
        refused("only a handheld has a card", folder, None, kind="xiao", build=Nodes("build").build(whole(node_program(21, 1))))
        # Of another signing than the file for the flash: the same images signed again.
        refused("not of one signing", folder, self.pack()[1])
        # Made at another commit, or from a tree with changes.
        refused("made at de78f65, not at 98bf8d6", self.pack(source="de78f65")[0], None, bench=False, build=Assemble("build").build(tbl=handheld_table(nodes=False)))
        refused("made at 98bf8d6\\+, not at 98bf8d6", *self.pack(source="98bf8d6+"))
        # A file changed after the list was written, a file missing, no list.
        changed, nodes = self.pack()
        (changed / "vendors.bin").write_bytes((changed / "vendors.bin").read_bytes()[:-1] + b"\1")
        refused("the card pack: the pack is not whole: vendors.bin is not what its list says", changed, nodes)
        os.remove(changed / "vendors.bin")
        refused("the card pack: the pack is not whole: vendors.bin is missing", changed, nodes)
        os.remove(changed / "lookout_card.json")
        refused("the card pack: no card pack there", changed, nodes)
        # A file a handheld does not take through its cable, one too large for it, one that is not what its name says.
        refused("holds notes.txt, which a handheld does not take", *self.pack(change={"notes.txt": b"x"}))
        refused("vendors_notice.txt is 65537 bytes, and a handheld takes 65536", *self.pack(change={"vendors_notice.txt": b"n" * 65537}))
        refused("vendors.bin is not a names file", *self.pack(change={"vendors.bin": b"LOV1" + b"\0" * 50}))
        refused("vendors_notice.txt contains this computer's home folder", *self.pack(change={"vendors_notice.txt": b"see /hm/someone/notes"}), home="/hm/someone")
        # Node images: signed by another key, built at another commit, another product's, for a board with no pack of its own.
        refused("not signed by the key", *self.pack(key=self.other_key, header=self.other_header))
        refused("build 0.1.0-DE78F65, not 98BF8D6", *self.pack(images=[whole(node_program(21, 1, commit=b"DE78F65"))]))
        refused("Skinwalker program", *self.pack(images=[whole(node_program(21, 1, product=b"SKINWALKER"))]))
        refused("lookout_node_4.bin, which a handheld does not take", self.pack(images=[whole(node_program(21, 4, kind=b"xiao"))])[0], None,
                build=Assemble("build").build(tbl=handheld_table(nodes=False)))
        # A description whose image is another's.
        swapped, nodes = self.pack()
        self.relist(swapped, {"lookout_node_1.bin": (swapped / "lookout_node_2.bin").read_bytes()})
        refused("the card pack's node images: the image for board 1 is not the one its description says", swapped, nodes)

    def test_a_bench_takes_a_pack_made_at_another_commit(self):
        folder, nodes = self.pack(source="98bf8d6+")
        _, plan = self.assemble(folder, nodes, bench=True)
        self.assertEqual(plan["card"]["pack"], "lookout-9.9.9-card")


def whole(image, extra=b""):
    """A made-up image filled out to whole 16 bytes, as a built one is."""
    image += extra
    return image + b"\0" * (-len(image) % 16)


def node_table():
    return (entry("nvs", 1, 2, 0x9000, 0x5000) + entry("otadata", 1, 0, 0xE000, 0x2000) +
            entry("app0", 0, 0x10, 0x10000, 0x330000) + entry("app1", 0, 0x11, 0x340000, 0x330000)).ljust(0xC00, b"\xFF")


def node_program(build, board, kind=None, commit=b"98BF8D6", product=b"LOOKOUT"):
    kind = kind or {1: b"xiao", 2: b"tdongle", 3: b"s31zero"}[board]
    return (b"\xE9" + b"\0" * 63 + b"LOOKOUT-NODE-IMAGE build=%d board=%d\0" % (build, board) +
            b"%s-IMAGE kind=%s build=0.1.0-%s\0" % (product, kind, commit) + b"\0" * 64)


if __name__ == "__main__":
    unittest.main()
