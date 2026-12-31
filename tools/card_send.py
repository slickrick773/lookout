#!/usr/bin/env python3
"""Put the card's small files on a 3.5" handheld's card through its cable.

    python3 tools/card_send.py PORT FILE...

FILE is one of the files the card's top folder holds, under its own name: vendors.bin,
lookout_node_N.bin, lookout_node_N.upd, lookout_watch.txt. The handheld takes a file into a temporary one,
reads it back, and gives it its name only when its SHA-256 is the one sent here, so a
transfer that breaks leaves the card as it was. It refuses while a recording or a node
update is running and while there is no card. docs/CARD_OVER_USB.md has the protocol;
src/card_put.h is the handheld's side.

The port is opened with pyserial's defaults and nothing is done to its control lines.
Opening it restarts the board, so the first answer is waited for.

tests/card_send_test.py runs this against the handheld's own logic through a made-up port.
"""
import argparse
import base64
import hashlib
import re
import sys
import time
import zlib
from pathlib import Path

IMAGE_MOST = 3264 * 1024
DESCRIPTION_MOST = 1023
VENDORS_MOST = 8 * 1024 * 1024
ALLOWED = {"vendors.bin": VENDORS_MOST}
for _board in (1, 2, 3):
    ALLOWED[f"lookout_node_{_board}.bin"] = IMAGE_MOST
    ALLOWED[f"lookout_node_{_board}.upd"] = DESCRIPTION_MOST
BOARD_MOST = 0x5F0000                   # The 4.3" board's own image and its description.
for _board in (1, 2):                   # 2: the handheld's own.
    ALLOWED[f"lookout_board_{_board}.bin"] = BOARD_MOST
    ALLOWED[f"lookout_board_{_board}.upd"] = DESCRIPTION_MOST
ALLOWED["lookout_watch.txt"] = 2048     # The holder's own watch names (docs/WATCH_NAMES.md).
TEXT_MOST = 64 * 1024                   # The card pack's list and its notice.
ALLOWED["lookout_card.json"] = ALLOWED["vendors_notice.txt"] = TEXT_MOST

PIECE = 150        # Bytes a line: a line of 224 at most, in the board's receive queue of 256.
PIECE_MOST = 360   # What the handheld takes in one line.
FAST = 921600      # Asked of a serial line while files go: the fastest a board's bridge has carried.
ANSWER = re.compile(rb"PUT,ok=([01]),at=(\d{1,9}),why=([a-z]{2,12})")
# Words that end a transfer for good, and words that mean ask again.
LATER = {"nocard", "busy"}
AGAIN = {"crc", "form", "long"}


class Refused(Exception):
    """The handheld said no, and why."""

    def __init__(self, why, at=0):
        super().__init__(why)
        self.why, self.at = why, at


class Silent(Exception):
    """No answer came, however often it was asked."""


def frame(body: bytes) -> bytes:
    return b"put " + body + b" %08x\n" % (zlib.crc32(body) & 0xFFFFFFFF)


def check(name: str, size: int) -> None:
    """The handheld would refuse these too: said here before anything is sent."""
    if name not in ALLOWED:
        raise ValueError(f"{name}: not a file the card's top folder holds ({', '.join(sorted(ALLOWED))})")
    if not size:
        raise ValueError(f"{name}: empty")
    if size > ALLOWED[name]:
        raise ValueError(f"{name}: {size} bytes, and it may have {ALLOWED[name]}")


class Sender:
    """One line out, one answer back, and the handheld's `at` believed over this side's count."""

    def __init__(self, port, piece=PIECE, answer_s=2.0, tries=8, ready_s=90.0, later_s=2.0, end_s=120.0,
                 clock=time.monotonic, sleep=time.sleep):
        if not 1 <= piece <= PIECE_MOST:
            raise ValueError(f"a piece is 1 to {PIECE_MOST} bytes")
        self.port, self.piece = port, piece
        self.answer_s, self.tries, self.ready_s, self.later_s, self.end_s = answer_s, tries, ready_s, later_s, end_s
        self.clock, self.sleep = clock, sleep
        self.held = b""
        self.unanswered = self.refused = self.other_lines = 0

    # Whole lines as they come. Anything that is not exactly an answer is the handheld's
    # own talk (counts of this and that) and is passed over.
    def _answers(self, wait):
        until = self.clock() + wait
        while True:
            while b"\n" in self.held:
                line, self.held = self.held.split(b"\n", 1)
                found = ANSWER.fullmatch(line.strip(b"\r"))
                if found:
                    yield found.group(1) == b"1", int(found.group(2)), found.group(3).decode()
                else:
                    self.other_lines += 1
            if self.clock() >= until:
                return
            got = self.port.read(self.port.in_waiting or 1)
            if got:
                self.held += got

    def _answer(self, wait):
        return next(self._answers(wait), None)

    def ask(self, body: bytes, wait=None):
        """Send a line; the first answer, or None. What was waiting before it is stale and dropped."""
        while self.port.in_waiting:
            got = self.port.read(self.port.in_waiting)
            if not got:
                break
            self.held += got
        for _ in self._answers(0):
            pass
        self.port.write(frame(body))
        return self._answer(self.answer_s if wait is None else wait)

    def hello(self, wait=60.0):
        """Wait for a handheld that answers: opening the port has just restarted it."""
        until = self.clock() + wait
        while self.clock() < until:
            answer = self.ask(b"?", 1.0)
            if answer:
                return answer
        raise Silent("nothing on this port answers; is it a 3.5\" handheld with this in its build?")

    def speed(self, baud, settle_s=0.08, tries=3):
        """Ask for another speed of the line and move to it. True if the other end answers at it.

        Only a board whose cable is a serial line offers one. A handheld's port has no speed of
        its own: it says the line does not read, and nothing is changed."""
        answer = self.ask(b"s %d" % baud)
        if not answer or not answer[0] or answer[2] != "speed":
            return False
        was = self.port.baudrate
        self.sleep(settle_s)                  # Its answer went at the old speed; the change follows it.
        self.port.baudrate = baud
        self.held = b""
        for _ in range(tries):
            if self.ask(b"?", 1.0):
                return True
        self.port.baudrate = was              # Nothing came at that speed. The board goes back by itself
        self.sleep(4.0)                       # after three seconds with no line it can read.
        self.held = b""
        return False

    def _begin(self, name, data):
        body = b"b %s %d %s" % (name.encode(), len(data), hashlib.sha256(data).hexdigest().encode())
        quiet, until = 0, self.clock() + self.ready_s
        while True:
            answer = self.ask(body)
            if answer is None:
                quiet += 1
                self.unanswered += 1
                if quiet >= self.tries:
                    raise Silent("no answer to begin")
                continue
            ok, at, why = answer
            if ok and why == "go":
                return at
            if ok:
                continue                      # Left over from the file before.
            if why in LATER and self.clock() < until:
                self.sleep(self.later_s)      # The card is mounting, or the makers' names are being read.
                continue
            if why in AGAIN:
                self.refused += 1
                quiet += 1
                if quiet >= self.tries:
                    raise Refused(why, at)
                continue
            raise Refused(why, at)

    def _why_dropped(self):
        answer = self.ask(b"?")
        return answer[2] if answer and not answer[0] else "idle"

    def send(self, name: str, data: bytes, progress=None):
        """The whole of one file. Returns counts; raises Refused or Silent."""
        check(name, len(data))
        began = self.clock()
        at = resumed = self._begin(name, data)
        stuck = 0
        while True:
            while at < len(data):
                answer = self.ask(b"d %d %s" % (at, base64.b64encode(data[at:at + self.piece])))
                if answer is None:
                    self.unanswered += 1
                    stuck += 1
                    if stuck >= self.tries:
                        raise Silent(f"no answer at {at} of {len(data)}")
                    continue
                ok, told, why = answer
                if why in ("go", "order") and told <= len(data):
                    # Where the next piece starts, by the handheld's count: on from a piece
                    # taken, back or on from one that was not the next.
                    if told != at or ok:
                        stuck = 0
                    at = told
                elif why in AGAIN:
                    self.refused += 1
                    stuck += 1
                    if stuck >= self.tries:
                        raise Refused(why, at)
                elif why == "idle":
                    raise Refused(self._why_dropped(), at)
                elif not ok:
                    raise Refused(why, told)
                else:
                    stuck += 1                # A word left over from before: ask again, but not for ever.
                    if stuck >= self.tries:
                        raise Silent(f"no sense at {at} of {len(data)}")
                if progress:
                    progress(at, len(data))
            # Every byte is there by the handheld's count. It reads the file back before it says done.
            until, asked = self.clock() + self.end_s, True
            answer = self.ask(b"e")
            while True:
                if answer is None:
                    if self.clock() >= until:
                        raise Silent("no word after end")
                    answer = self.ask(b"?" if asked else b"e", 3.0)
                    continue
                ok, told, why = answer
                if ok and why == "done" and told == len(data):
                    return {"bytes": len(data), "seconds": self.clock() - began, "resumed_at": resumed,
                            "unanswered": self.unanswered, "refused": self.refused}
                if not ok and why == "short":
                    at = told
                    break                     # It has fewer than was sent: on from where it stands.
                if not ok and why in AGAIN:
                    self.refused += 1
                    answer = self.ask(b"e")
                    continue
                if not ok and why == "idle":
                    raise Refused(self._why_dropped(), told)
                if not ok:
                    raise Refused(why, told)
                answer = self._answer(3.0)    # Checking, or a word left over: the verdict is still to come.
            if at >= len(data):
                raise Refused("short", at)


WORDS = {
    "name": "the handheld does not take a file of that name",
    "size": "the handheld does not take a file of that size",
    "nocard": "no card in the handheld",
    "recording": "a recording is running: stop it first",
    "update": "the handheld is updating its nodes: wait for it, or STOP",
    "busy": "the card is taken up with something else: try again in a minute",
    "card": "the card refused a write",
    "hash": "what the card holds is not what was sent: the old file is still there",
    "swap": "the file could not be given its name: the old file is still there",
    "quiet": "the handheld heard nothing for a minute and dropped it",
    "idle": "the handheld dropped it",
}


def main(arguments=None) -> int:
    parser = argparse.ArgumentParser(description="Put the card's small files on a 3.5\" handheld's card through its cable.")
    parser.add_argument("port")
    parser.add_argument("files", nargs="+", type=Path)
    parser.add_argument("--piece", type=int, default=PIECE, help=f"bytes a line (default {PIECE}, at most {PIECE_MOST})")
    parser.add_argument("--wait", type=float, default=60.0, help="seconds to wait for the handheld to answer after the port opens")
    parser.add_argument("--baud", type=int, default=FAST,
                        help=f"the speed asked for while the files go, where the cable is a serial line (default {FAST}; 0 asks for none). "
                             "A handheld's port has no speed: it refuses, and nothing changes")
    options = parser.parse_args(arguments)
    try:
        files = [(path.name, path.read_bytes()) for path in options.files]
        for name, data in files:
            check(name, len(data))
    except (OSError, ValueError) as problem:
        print(problem, file=sys.stderr)
        return 2
    import serial  # pyserial; here so that the desk test needs none.

    # pyserial's defaults: setting DTR or RTS false before opening restarts these boards.
    with serial.Serial(options.port, 115200, timeout=0.05) as port:
        sender = Sender(port, piece=options.piece)
        fast = False
        try:
            sender.hello(options.wait)
            if options.baud:
                fast = sender.speed(options.baud)
                if fast:
                    print(f"line speed: {options.baud} baud")
            for name, data in files:
                told = [0.0]

                def progress(at, of, name=name):
                    if time.monotonic() - told[0] >= 1.0 or at == of:
                        told[0] = time.monotonic()
                        print(f"\r{name}: {at * 100 // of:3d} %", end="", flush=True)

                result = sender.send(name, data, progress)
                rate = result["bytes"] / result["seconds"] if result["seconds"] else 0
                print(f"\r{name}: {result['bytes']} bytes in {result['seconds']:.1f} s ({rate / 1000:.1f} kB/s), "
                      f"{result['unanswered']} unanswered, {result['refused']} refused lines")
        except Refused as problem:
            print(f"\nrefused ({problem.why}): {WORDS.get(problem.why, 'see docs/CARD_OVER_USB.md')}", file=sys.stderr)
            return 1
        except Silent as problem:
            print(f"\n{problem}", file=sys.stderr)
            return 1
        finally:
            if fast:                          # Back to the speed everything else reads the line at.
                sender.ask(b"s 115200")
                port.baudrate = 115200
    return 0


if __name__ == "__main__":
    sys.exit(main())
