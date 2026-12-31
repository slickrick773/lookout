"""tools/card_send.py against the handheld's own logic, at the desk.

The handheld is build/card-put-device (tests/card_put_device.cpp: src/card_put.h with a
folder for a card), and the port is its two pipes dressed as pyserial's. No board and no
serial port is opened. Made-up contents only.
"""
import base64
import hashlib
import os
import re
import select
import subprocess
import sys
import tempfile
import time
from pathlib import Path

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "tools"))
import card_send  # noqa: E402

DEVICE = root / "build" / "card-put-device"


class FakePort:
    """What card_send asks of a pyserial port: write, read, in_waiting."""

    def __init__(self, folder, *options):
        self.process = subprocess.Popen([str(DEVICE), str(folder), *options], stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
        self.out = self.process.stdout.fileno()
        self.timeout = 0.02
        self.sent = bytearray()
        self.gone = False                     # The far end has closed: from then on, silence.

    @property
    def in_waiting(self):
        return 1 if not self.gone and select.select([self.out], [], [], 0)[0] else 0

    def read(self, size=1):
        if self.gone or not select.select([self.out], [], [], self.timeout)[0]:
            if self.gone:
                time.sleep(self.timeout)
            return b""
        got = os.read(self.out, max(size, 4096))
        self.gone = not got
        return got

    def write(self, data):
        self.sent += data
        try:
            self.process.stdin.write(data)
        except BrokenPipeError:
            pass                              # The cable is out: nothing says so, as on a real port.
        return len(data)

    def close(self):
        try:
            self.process.stdin.close()
        except BrokenPipeError:
            pass
        self.process.wait(timeout=5)
        self.process.stdout.close()


def made_up(count, seed):
    """Line ends, returns, zeros and everything else."""
    out, state = bytearray(count), seed
    for i in range(count):
        state = (state * 1664525 + 1013904223) & 0xFFFFFFFF
        pick = state >> 24
        out[i] = 10 if pick < 40 else 13 if pick < 70 else 0 if pick < 90 else (state >> 16) & 255
    return bytes(out)


def sender(port, **more):
    return card_send.Sender(port, answer_s=0.25, later_s=0.05, **more)


def listing(folder):
    return sorted(p.name for p in Path(folder).iterdir())


def run():
    assert DEVICE.exists(), "build/card-put-device first: make card-put-test"
    names = made_up(60_001, 1)
    image = made_up(41_000, 2)
    words = b"board=1\nbuild=21\nsize=41000\n" + made_up(200, 3)
    old = made_up(7_000, 4)

    # The line is the handheld's: its checksum is zlib's, its names and sizes the header's.
    assert card_send.frame(b"?") == b"put ? 6464c2b0\n"
    header = (root / "src" / "card_put.h").read_text()
    for name in card_send.ALLOWED:
        assert f'"{name}"' in header, name
    assert len(re.findall(r'\{"[a-z0-9_.]+",(?:vendorsMost|imageMost|boardMost|descriptionMost|watchMost|textMost)\}', header)) == len(card_send.ALLOWED)
    assert "imageMost=3264u*1024u" in header and "descriptionMost=1023" in header and "vendorsMost=8u*1024u*1024u" in header
    assert f"pieceUsual={card_send.PIECE}" in header and f"pieceMost={card_send.PIECE_MOST}" in header
    longest = card_send.frame(b"d %d %s" % (card_send.VENDORS_MOST - 1, b"A" * 200))
    assert len(longest) == 224, len(longest)

    # Refused here, before a byte goes anywhere.
    for name, size in (("notes.txt", 10), ("../vendors.bin", 10), ("vendors.bin", 0), ("vendors.bin", card_send.VENDORS_MOST + 1),
                       ("lookout_node_1.upd", 1024), ("lookout_node_4.bin", 10)):
        try:
            card_send.check(name, size)
        except ValueError:
            continue
        raise AssertionError((name, size))

    with tempfile.TemporaryDirectory() as folder:
        # Three files through a port full of the handheld's other lines, over one that is there already.
        (Path(folder) / "vendors.bin").write_bytes(old)
        port = FakePort(folder, "--chatter")
        s = sender(port)
        assert s.hello(5.0) == (True, 0, "idle")
        seen = []
        for name, data in (("vendors.bin", names), ("lookout_node_1.bin", image), ("lookout_node_1.upd", words)):
            result = s.send(name, data, lambda at, of: seen.append((at, of)))
            assert result["bytes"] == len(data) and result["resumed_at"] == 0 and result["unanswered"] == 0, result
            assert (Path(folder) / name).read_bytes() == data
        assert listing(folder) == ["lookout_node_1.bin", "lookout_node_1.upd", "vendors.bin"]
        assert seen[0] == (150, 60_001) and (60_001, 60_001) in seen and s.other_lines > 1000
        # Nothing of a file went out as itself: every byte sent is printable or a line end.
        assert all(b == 10 or 32 <= b < 127 for b in port.sent)
        assert max(len(line) for line in port.sent.split(b"\n")) + 1 <= 224
        port.close()

    with tempfile.TemporaryDirectory() as folder:
        # Answers that never arrive, one cut short and run into another line, lines garbled on the way in.
        (Path(folder) / "vendors.bin").write_bytes(old)
        port = FakePort(folder, "--chatter", "--drop", "1", "--drop", "6", "--drop", "7", "--tear", "12", "--garble", "20", "--garble", "33",
                        "--drop", "405", "--tear", "407")
        s = sender(port)
        result = s.send("vendors.bin", names)
        assert (Path(folder) / "vendors.bin").read_bytes() == names and listing(folder) == ["vendors.bin"]
        assert result["unanswered"] >= 5 and result["refused"] == 2, result
        port.close()

    with tempfile.TemporaryDirectory() as folder:
        # Busy at first (the makers' names being read after a start), then clear: waited for.
        port = FakePort(folder, "--gate", "busy", "--gate-clear-after-ms", "400")
        began = time.monotonic()
        result = sender(port).send("lookout_node_2.upd", words)
        assert time.monotonic() - began >= 0.3 and (Path(folder) / "lookout_node_2.upd").read_bytes() == words
        port.close()
        # Never clear: given up on, with the word.
        port = FakePort(folder, "--gate", "nocard")
        try:
            sender(port, ready_s=0.3).send("vendors.bin", names)
            raise AssertionError("sent with no card")
        except card_send.Refused as problem:
            assert problem.why == "nocard"
        port.close()
        assert listing(folder) == ["lookout_node_2.upd"]

    for word in ("recording", "update"):
        with tempfile.TemporaryDirectory() as folder:
            (Path(folder) / "vendors.bin").write_bytes(old)
            # Refused at the start: not waited for.
            port = FakePort(folder, "--gate", word)
            try:
                sender(port).send("vendors.bin", names)
                raise AssertionError(word)
            except card_send.Refused as problem:
                assert problem.why == word
            port.close()
            # Started in the middle of the file: dropped, and the old file is as it was.
            port = FakePort(folder, "--gate-at-line", "40", word)
            try:
                sender(port).send("vendors.bin", names)
                raise AssertionError(word)
            except card_send.Refused as problem:
                assert problem.why == word, problem.why
            port.close()
            assert listing(folder) == ["vendors.bin"] and (Path(folder) / "vendors.bin").read_bytes() == old

    with tempfile.TemporaryDirectory() as folder:
        # The card does not hold what it was given: told, and the old file stays.
        (Path(folder) / "vendors.bin").write_bytes(old)
        port = FakePort(folder, "--flip")
        try:
            sender(port).send("vendors.bin", names)
            raise AssertionError("a changed file was called done")
        except card_send.Refused as problem:
            assert problem.why == "hash"
        port.close()
        assert listing(folder) == ["vendors.bin"] and (Path(folder) / "vendors.bin").read_bytes() == old

        # The cable pulled in the middle: given up on in bounded time, the old file as it was.
        port = FakePort(folder, "--die-at-line", "50")
        began = time.monotonic()
        try:
            sender(port, tries=4).send("vendors.bin", names)
            raise AssertionError("sent to nobody")
        except card_send.Silent:
            pass
        assert time.monotonic() - began < 5
        port.close()
        assert (Path(folder) / "vendors.bin").read_bytes() == old

        # The computer's side stopped in the middle and started again on the same handheld:
        # carried on from where the handheld stands, not from the start.
        port = FakePort(folder)
        first = sender(port)
        assert first.ask(b"b vendors.bin %d %s" % (len(names), hashlib.sha256(names).hexdigest().encode())) == (True, 0, "go")
        at = 0
        while at < 30_000:
            ok, at, why = first.ask(b"d %d %s" % (at, base64.b64encode(names[at:at + 150])))
            assert ok and why == "go"
        result = sender(port).send("vendors.bin", names)
        assert result["resumed_at"] == 30_000 and (Path(folder) / "vendors.bin").read_bytes() == names
        # A piece size the handheld takes at most, and one beyond it refused here.
        result = sender(port, piece=card_send.PIECE_MOST).send("lookout_node_3.bin", image)
        assert (Path(folder) / "lookout_node_3.bin").read_bytes() == image
        try:
            sender(port, piece=card_send.PIECE_MOST + 1)
            raise AssertionError("a piece too large")
        except ValueError:
            pass
        port.close()
        assert listing(folder) == ["lookout_node_3.bin", "vendors.bin"]

    # The tool opens the port with pyserial's defaults and touches no control line.
    source = (root / "tools" / "card_send.py").read_text()
    code = "\n".join(line.split("#")[0] for line in source.splitlines())
    # Another speed asked of a handheld: its port has none, so the ask is refused, the port is left as it was
    # (the made-up one has no speed to set at all), and a file goes as ever.
    with tempfile.TemporaryDirectory() as folder:
        port = FakePort(folder)
        s = sender(port)
        s.hello(5.0)
        assert s.speed(230400) is False and not hasattr(port, "baudrate")
        assert s.send("lookout_node_1.upd", words)["bytes"] == len(words)
        port.close()
        assert (Path(folder) / "lookout_node_1.upd").read_bytes() == words

    assert "serial.Serial(options.port, 115200, timeout=0.05)" in code
    assert not re.search(r"\b(dtr|rts|dsrdtr|rtscts|setdtr|setrts)\b", code, re.I), "leave the control lines alone"
    print("card send: three files through a talking port; answers lost, torn and lines garbled; busy waited for; "
          "refused for a recording, an update and no card; a changed file refused; the cable pulled; carried on after a stop; "
          "another speed refused by a handheld and nothing changed")


if __name__ == "__main__":
    run()
