#!/usr/bin/env python3
"""Read a handheld's clock against this computer's, without restarting the board.

usage: read_clock.py PORT [SECONDS]

The handheld's GPS line, once a minute, ends with `clock_sets` (how many times the GPS has
set the clock since the start) and `clock` (the board's clock as it printed the line, in
seconds since 1970). This opens the port as tools/listen.py does, waits for such lines for
SECONDS (130 if not given) and says of each how far the board's clock is from the
computer's. The computer's own clock is the measure, so it is as right as that is; a line
takes some milliseconds to arrive. Counts only. Needs pyserial.
"""
import re
import sys
import time

LINE = re.compile(r"\bGPS,.*?\bfix=(\d+),.*?\bclock_sets=(\d+),clock=(-?\d+)")
DATED_AFTER = 1672531200        # 2023-01-01: before it the clock has not been set.


def read(line):
    """(fix, clock_sets, clock) from a GPS line, or None."""
    found = LINE.search(line)
    return tuple(int(v) for v in found.groups()) if found else None


def say(reading, now):
    fix, sets, clock = reading
    if clock < DATED_AFTER:
        return "clock not set this start (clock_sets=%d, fix=%d)" % (sets, fix)
    off = clock - now
    how = "level with" if abs(off) < 1.5 else ("%d s behind" % round(-off) if off < 0 else "%d s ahead of" % round(off))
    return "the board's clock is %s the computer's (clock_sets=%d, fix=%d)" % (how, sets, fix)


def main(port, seconds):
    import serial
    link = serial.Serial()
    link.port = port
    link.baudrate = 115200
    link.timeout = 0.25
    link.open()
    began = time.time()
    held = b""
    seen = 0
    while time.time() - began < seconds:
        held += link.read(4096)
        now = time.time()
        while b"\n" in held:
            line, held = held.split(b"\n", 1)
            reading = read(line.decode("utf-8", "replace"))
            if reading:
                seen += 1
                print("%s UTC: %s" % (time.strftime("%H:%M:%S", time.gmtime(now)), say(reading, now)), flush=True)
    link.close()
    if not seen:
        print("No GPS line with a clock in %d s: a build from before the clock was printed, or the wrong port." % seconds)
    return 0 if seen else 1


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    sys.exit(main(sys.argv[1], float(sys.argv[2]) if len(sys.argv) == 3 else 130))
