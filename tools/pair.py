#!/usr/bin/env python3
"""Pair every Lookout board that is plugged in, by cable, in one go.

    python3 tools/pair.py              hand the key to every board
    python3 tools/pair.py --who        only say what each board is, and its six digits
    python3 tools/pair.py --forget     have the nodes forget their key

One board has the key: the 4.3" board, or a handheld (SETTINGS, NODES + PHONE, PAIRING, NEW KEY). Start this,
and press GIVE KEY on that board's screen when it asks. Every other board plugged in is then given the key
and must answer with the same six digits, which are the ones on the screen.

It looks at the USB serial ports a Lookout board can be on. --port PORT (as often as needed) names them instead;
--skip PORT leaves one alone. A board that is not a Lookout, or is older than pairing, does not answer and is left as it is.

What is printed is each port, what the board is, and the digits: never the key. The key is held in this program's
memory while it runs, and is written nowhere. src/pairing.h is the boards' side. Needs pyserial.
"""
import argparse
import re
import secrets
import sys
import threading
import time
import zlib

VENDORS = {0x303A, 0x1A86}      # Espressif's own USB, and the 4.3" board's bridge.
IS = re.compile(rb"PAIR,IS,(node|handheld|manager),(open|locked|shut),(-|\d{6}),([01])")
KEY = re.compile(rb"(PAIR,KEY,([0-9a-f]{64}),(\d{6})),([0-9a-f]{8})")
TOOK = re.compile(rb"PAIR,TOOK,(\d{6})")
NO = re.compile(rb"PAIR,NO,(\w+)")
FORGOT = re.compile(rb"PAIR,FORGOT")
ANY = re.compile(rb"PAIR,(?:IS|KEY|TOOK|NO|FORGOT)\b[^\r\n]*")
KINDS = {"node": "node", "handheld": "handheld", "manager": '4.3" board'}
WHY = {
    "not_giving": "it is not giving its key",
    "giving": "it is giving its own key",
    "store": "it could not save the key",
    "on_its_page": "a board with a screen forgets on its PAIRING page",
    "line": "what was sent did not arrive whole",
}


def sealed(line):
    """A line with the CRC-32 of all before it."""
    return line + b",%08x" % zlib.crc32(line)


def spaced(digits):
    return digits[:3] + " " + digits[3:]


class Board:
    """One port and what is said on it. A node looks at its cable once a round, which is a few seconds."""

    def __init__(self, name, port, again=8.0):
        self.name, self.port, self.again = name, port, again
        self.held = b""
        self.kind = self.state = self.digits = None
        self.giving = False
        self.problem = ""

    def ask(self, line, wanted, seconds):
        """The first answer that fits, or that is a refusal; None when nothing comes. Asked again as time passes."""
        until, next_at = time.monotonic() + seconds, 0.0
        self.held = b""
        try:
            while time.monotonic() < until:
                if time.monotonic() >= next_at:
                    # An empty line first: whatever was left half said ends there.
                    self.port.write(b"\n" + line + b"\n")
                    next_at = time.monotonic() + self.again
                self.held += self.port.read(4096)
                while b"\n" in self.held:
                    text, self.held = self.held.split(b"\n", 1)
                    said = ANY.search(text)
                    if not said:
                        continue
                    found = wanted.search(said.group())
                    refused = NO.match(said.group())
                    if refused and refused.group(1) == b"line":
                        next_at = min(next_at, time.monotonic() + 0.2)      # Not whole: again at once.
                        continue
                    if found or refused:
                        return found or refused
                self.held = self.held[-4096:]
        except OSError:                          # serial.SerialException is one: unplugged.
            self.problem = "the port closed"
        return None

    def who(self, seconds):
        said = self.ask(b"PAIR,WHO", IS, seconds)
        if not said or said.re is not IS:
            return False
        kind, state, digits, giving = (g.decode() for g in said.groups())
        self.kind, self.state, self.giving = kind, state, giving == "1"
        self.digits = digits if digits != "-" else None
        return True

    def key(self):
        """The key, from a board that is giving it: it comes added to 32 bytes made here, and is taken apart here."""
        hide = secrets.token_bytes(32)
        said = self.ask(sealed(b"PAIR,ASK," + hide.hex().encode()), KEY, 20)
        if not said or said.re is not KEY:
            self.problem = self.problem or refusal(said)
            return None, None
        if b"%08x" % zlib.crc32(said.group(1)) != said.group(4):
            self.problem = WHY["line"]
            return None, None
        mixed = bytes.fromhex(said.group(2).decode())
        return bytearray(a ^ b for a, b in zip(mixed, hide)), said.group(3).decode()

    def take(self, key, digits, seconds):
        said = self.ask(sealed(b"PAIR,TAKE,%s,%d" % (bytes(key).hex().encode(), int(time.time()))), TOOK, seconds)
        if not said or said.re is not TOOK:
            self.problem = self.problem or refusal(said)
            return False
        # And asked again: what counts is what it has now.
        if not self.who(seconds) or self.state != "locked" or self.digits != digits:
            self.problem = self.problem or "its digits are not the same"
            return False
        return True

    def forget(self, seconds):
        said = self.ask(b"PAIR,FORGET", FORGOT, seconds)
        if not said or said.re is not FORGOT:
            self.problem = self.problem or refusal(said)
            return False
        self.state, self.digits = "open", None
        return True


def refusal(said):
    return WHY.get(said.group(1).decode(), "it refused") if said else "no answer"


def every(boards, work):
    """`work` on each board at the same time; what each came to, in order."""
    out = [None] * len(boards)

    def one(i):
        out[i] = work(boards[i])

    tasks = [threading.Thread(target=one, args=(i,), daemon=True) for i in range(len(boards))]
    for t in tasks:
        t.start()
    for t in tasks:
        t.join()
    return out


def line_of(b):
    state = {"locked": "paired, " + spaced(b.digits or "      "), "open": "no key", "shut": "cannot use its key"}[b.state]
    return f"  {b.name}: {KINDS[b.kind]}, {state}"


def found(boards, seconds, say):
    known = [b for b, ok in zip(boards, every(boards, lambda b: b.who(seconds))) if ok]
    silent = len(boards) - len(known)
    if silent:
        say(f"{silent} port{'' if silent == 1 else 's'} did not answer: not a Lookout, or a build from before pairing.")
    return known


def pair(boards, say=print, seconds=25, wait=120, pause=1.0):
    """True when every other board has the giver's key and says so."""
    say(f"Asking {len(boards)} port{'' if len(boards) == 1 else 's'}. A node may take some seconds to answer.")
    known = found(boards, seconds, say)
    screens = [b for b in known if b.kind != "node"]
    if not screens:
        say('No board with a screen answered. Plug in the 4.3" board or a handheld as well.')
        return False
    until, told = time.monotonic() + wait, False
    while not any(b.giving for b in screens):
        if not told:
            say("On the board that has the key: SETTINGS, NODES + PHONE, PAIRING, GIVE KEY." if any(b.state == "locked" for b in screens)
                else "None of these boards has a key. If another board of yours has one, stop and plug that one in too. If none has: on one with a screen, SETTINGS, NODES + PHONE, PAIRING, NEW KEY, then GIVE KEY.")
            told = True
        if time.monotonic() > until:
            say("Nobody pressed GIVE KEY. Nothing was changed.")
            return False
        time.sleep(pause)
        every(screens, lambda b: b.who(5))
    givers = [b for b in screens if b.giving]
    if len(givers) > 1:
        say("Two boards are giving a key. Press GIVE KEY on one alone. Nothing was changed.")
        return False
    giver = givers[0]
    key, digits = giver.key()
    if key is None:
        say(f"The key did not come from {giver.name}: {giver.problem}. Nothing was changed.")
        return False
    try:
        others = [b for b in known if b is not giver]
        had = [b for b in others if b.state == "locked" and b.digits == digits]
        say(f"The key's six digits: {spaced(digits)}. They are on that board's screen. {len(had)} of {len(others)} already have it.")
        # One that has it already is given it again: that lifts its start number, which a restored backup takes back (src/pairing.h).
        good = every(others, lambda b: b.take(key, digits, seconds))
        giver.take(key, digits, seconds)      # Its own too. A build from before this says no, and nothing is lost by it.
    finally:
        for i in range(len(key)):
            key[i] = 0
    for b, ok in zip(others, good):
        say(line_of(b) if ok else f"  {b.name}: {KINDS[b.kind]}, {'had the key, NOT GIVEN IT AGAIN' if b in had else 'NOT PAIRED'}: {b.problem}")
    done = len(others) - good.count(False)
    say(f"{done} of {len(others)} paired.")
    return done == len(others)


def forget(boards, say=print, seconds=25):
    nodes = [b for b in found(boards, seconds, say) if b.kind == "node"]
    good = every(nodes, lambda b: b.forget(seconds))
    for b, ok in zip(nodes, good):
        say(line_of(b) if ok else f"  {b.name}: node, NOT DONE: {b.problem}")
    say(f"{good.count(True)} of {len(nodes)} nodes have no key now.")
    return all(good)


def main():
    options = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    options.add_argument("--who", action="store_true")
    options.add_argument("--forget", action="store_true")
    options.add_argument("--port", action="append", default=[])
    options.add_argument("--skip", action="append", default=[])
    options = options.parse_args()
    import serial
    from serial.tools import list_ports

    names = options.port or sorted(p.device for p in list_ports.comports() if p.vid in VENDORS)
    boards = []
    for name in names:
        if name in options.skip:
            continue
        try:
            # pyserial's defaults: setting DTR or RTS false before opening restarts these boards.
            boards.append(Board(name, serial.Serial(name, 115200, timeout=0.05, write_timeout=2)))
        except OSError as e:
            print(f"  {name}: could not be opened ({type(e).__name__}). Is another program using it?")
    if not boards:
        sys.exit("No board to ask.")
    if options.who:
        for b in found(boards, 25, print):
            print(line_of(b))
        return
    sys.exit(0 if (forget if options.forget else pair)(boards) else 1)


if __name__ == "__main__":
    main()
