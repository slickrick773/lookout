#!/usr/bin/env python3
"""Listen to a board's serial port without restarting it.

usage: listen.py PORT SECONDS

Opens the port and leaves its two control lines as the driver sets them, which is not the
pattern that resets the chip, then prints what the board says for that long, each line with
the time since listening began. Needs pyserial.

Why this exists: the capture tool that restarts the board first (so that a log starts at the
start) does it with the reset the USB port offers. On this board that reset is sometimes
followed by a loop of silent restarts in which the application never starts, and it also
loses whatever the board was doing. To watch a running board, listen; do not restart it.
"""
import sys
import time

import serial


def main(port, seconds):
    link = serial.Serial()
    link.port = port
    link.baudrate = 115200
    link.timeout = 0.25
    link.open()
    began = time.time()
    held = b""
    while time.time() - began < seconds:
        held += link.read(4096)
        while b"\n" in held:
            line, held = held.split(b"\n", 1)
            print("t=%6.2fs %s" % (time.time() - began, line.decode("utf-8", "replace").rstrip("\r")), flush=True)
    link.close()


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], float(sys.argv[2]))
