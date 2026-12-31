"""tools/pair.py against the boards' own logic, at the desk: several made-up boards at once, no port opened.

Every board is build/pairing-device (tests/pairing_device.cpp). The keys are made as the test runs and thrown away.
"""
import os
import select
import subprocess
import sys
import time
from pathlib import Path

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "tools"))
import pair  # noqa: E402

made = []


class FakePort:
    def __init__(self, *options):
        self.process = subprocess.Popen([str(root / "build" / "pairing-device"), *options], stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
        self.heard, self.sent = bytearray(), bytearray()
        made.append(self)

    def read(self, size=1):
        if not select.select([self.process.stdout], [], [], 0.02)[0]:
            return b""
        got = os.read(self.process.stdout.fileno(), size)
        if not got:
            raise OSError("gone")
        self.heard += got
        return got

    def write(self, data):
        self.sent += data
        self.process.stdin.write(data)
        return len(data)


def boards(*each):
    return [pair.Board(f"port{i}", FakePort(*e.split()), again=0.5) for i, e in enumerate(each)]


sent = []       # How often each board of the last run was handed a key.


def run(those, work=pair.pair, **more):
    said = []
    more = {"seconds": 3, **({"wait": 3, "pause": 0.05} if work is pair.pair else {}), **more}
    good = work(those, say=said.append, **more)
    text = "\n".join(said)
    # The keys handed over: none may be in what was printed, nor in what any board said on its cable.
    for port in made:
        for part in bytes(port.sent).split(b"PAIR,TAKE,")[1:]:
            key = part[:64]
            assert len(key) == 64 and key != b"0" * 64
            for i in range(0, 57):
                assert key[i:i + 8].decode() not in text
                assert not any(key[i:i + 8] in p.heard for p in made)
    sent[:] = [bytes(port.sent).count(b"PAIR,TAKE,") for port in made]
    for port in made:
        port.process.kill()
        port.process.wait()
        port.process.stdin.close()
        port.process.stdout.close()
    made.clear()
    return good, text, those


# A whole hub: the 4.3" board, a handheld and six nodes, slow and talkative, one line spoiled on the way.
good, text, those = run(boards("manager --key --give --chatter", "handheld --chatter", "node --round-ms 400 --chatter", "node --garble 2", "node --round-ms 200", "node", "node --chatter", "node"))
assert good and "7 of 7 paired." in text and "0 of 7 already have it" in text, text
digits = {b.digits for b in those[1:]}
assert len(digits) == 1 and pair.spaced(digits.pop()) in text
# GIVE KEY pressed only after it asks; and a handheld gives as well as the 4.3" board does.
good, text, _ = run(boards("handheld --give-after-ms 600", "node"))
assert good and "NEW KEY, then GIVE KEY" in text and "1 of 1 paired." in text, text
# Nobody presses it; no screen; two press it: nothing is changed.
good, text, those = run(boards("manager --key", "node"), wait=0.5)
assert not good and "Nobody pressed" in text and those[1].state == "open", text
good, text, _ = run(boards("node", "node"))
assert not good and "No board with a screen" in text, text
good, text, those = run(boards("manager --key --give", "handheld --key --give", "node"))
assert not good and "Two boards" in text and those[2].state == "open", text
# A board that cannot save it, one that is pulled out, one that never answers: said, and the rest are paired.
good, text, _ = run(boards("manager --key --give", "node --refuse-writes", "node", "node --die-at-line 2", "node --die-at-line 1"))
assert not good and "port1: node, NOT PAIRED: it could not save the key" in text and "port3: node, NOT PAIRED: the port closed" in text, text
assert "1 port did not answer" in text and "1 of 3 paired." in text, text
# A board with another key is given this one; one that has it already is given it again, and so is the giver.
good, text, those = run(boards("manager --key --give", "handheld --key", "node --key"))
assert good and "2 of 2 paired." in text, text
assert all(sent), sent
# FORGET is a node's; a board with a screen keeps its key.
good, text, those = run(boards("manager --key", "node --key", "node"), pair.forget)
assert good and "2 of 2 nodes have no key now." in text and those[0].state == "locked", text
print("pair.py: a hub of eight paired at once, slow, noisy and with a spoiled line; refusals said and nothing half done; the key in no output")
