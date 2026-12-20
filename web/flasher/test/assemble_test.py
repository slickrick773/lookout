#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Host tests for web/flasher/assemble.py. Run: python3 web/flasher/test/assemble_test.py"""
import re, hashlib, json, os, struct, sys, tempfile, unittest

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


def node_table():
    return (entry("nvs", 1, 2, 0x9000, 0x5000) + entry("otadata", 1, 0, 0xE000, 0x2000) +
            entry("app0", 0, 0x10, 0x10000, 0x330000) + entry("app1", 0, 0x11, 0x340000, 0x330000)).ljust(0xC00, b"\xFF")


def node_program(build, board, kind=None, commit=b"98BF8D6", product=b"LOOKOUT"):
    kind = kind or {1: b"xiao", 2: b"tdongle"}[board]
    return (b"\xE9" + b"\0" * 63 + b"LOOKOUT-NODE-IMAGE build=%d board=%d\0" % (build, board) +
            b"%s-IMAGE kind=%s build=0.1.0-%s\0" % (product, kind, commit) + b"\0" * 64)


if __name__ == "__main__":
    unittest.main()
