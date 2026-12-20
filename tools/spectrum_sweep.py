#!/usr/bin/env python3
"""Run a HackRF sweep of one band at the settings that band wants, for spectrum_report.py.

    spectrum_sweep.py 2.4 sweep24.csv --port /dev/cu.usbmodemNNNN
    spectrum_sweep.py 5 sweep5.csv --amp --port /dev/cu.usbmodemNNNN

One band a run, three minutes unless told otherwise:

- 2.4: 2400 to 2500 MHz at -l 16 -g 16, the amplifier off. Higher gains reach the top of the
  scale there and every channel then reads alike.
- 5: 5150 to 5900 MHz at -l 40 -g 32. With --amp the amplifier is on, which 5 GHz needs to
  show the faint beacons the nodes count. Give --amp only with the HackRF six feet or more
  from the nodes and the handhelds: a HackRF One's input is rated to -5 dBm and a node
  inches away is near that before the amplifier. Without --amp it runs with it off and
  shows the strong bursts only.

The amplifier is switched off again when the sweep ends, however it ends: the HackRF keeps
it on between runs otherwise.

With --port the handheld's serial line is read beside the sweep and the count of node
reports at the start and end is printed, for spectrum_report.py's --reports. The port is
opened with its control lines left alone, which does not restart the board. Counts only.
Needs pyserial for that, and hackrf_sweep on the path always.

For the rig's share, run it twice at the same place: nodes on, then nodes powered off
(switching NODES off on the handheld does not silence them), and give the second to
spectrum_report.py as --nodes-off.

Receive only. Nothing here transmits.
"""
import argparse
import re
import signal
import subprocess
import sys
import tempfile
import threading
import time

BANDS = {
    "2.4": {"span": "2400:2500", "lna": 16, "vga": 16},
    "5": {"span": "5150:5900", "lna": 40, "vga": 32},
}
REPORTS = re.compile(r"^NODES,live=(\d+),.*?\breports=(\d+)")


def command(band, out_path, amp=False):
    """The hackrf_sweep command for a band. The amplifier is always named, on or off."""
    settings = BANDS[band]
    if amp and band != "5":
        raise ValueError("the amplifier is for 5 GHz only: 2.4 GHz reaches the top of the scale without it")
    return ["hackrf_sweep", "-f", settings["span"], "-w", "1000000", "-a", "1" if amp else "0",
            "-l", str(settings["lna"]), "-g", str(settings["vga"]), "-N", "100000000", "-r", str(out_path)]


def amplifier_off():
    """One short sweep that names the amplifier off, so that the HackRF does not keep it on."""
    return ["hackrf_sweep", "-f", "2400:2420", "-w", "1000000", "-a", "0", "-l", "16", "-g", "16", "-N", "1",
            "-r", "/dev/null"]


def node_lines(lines):
    """From a handheld's serial lines: (live nodes, node reports) of each NODES line that
    has them, in order. Nothing else of a line is kept."""
    out = []
    for line in lines:
        found = REPORTS.match(line.strip())
        if found:
            out.append((int(found.group(1)), int(found.group(2))))
    return out


def summary(seen):
    """What to say of the node lines heard during a sweep."""
    if not seen:
        return ("No NODES line with a count of reports was heard: the handheld's node link is off, "
                "or no node is on.")
    fewest, most = min(n for n, _ in seen), max(n for n, _ in seen)
    said = "Nodes live: %s at %d lines. Node reports: %d at the first, %d at the last." % (
        fewest if fewest == most else "%d to %d" % (fewest, most), len(seen), seen[0][1], seen[-1][1])
    if seen[-1][1] < seen[0][1]:
        return said + " The count went down: the handheld restarted, and these minutes are not to be used."
    return said + "\n  spectrum_report.py SWEEP --channels CHANNELS --coverage COVERAGE --reports %d %d" % (
        seen[0][1], seen[-1][1])


def listen(port, stop, lines):
    import serial  # Only when a port is named.
    link = serial.Serial()
    link.port = port
    link.baudrate = 115200
    link.timeout = 0.25
    link.open()  # Control lines as the driver sets them: lowering them restarts the board.
    held = b""
    try:
        while not stop.is_set():
            held += link.read(4096)
            while b"\n" in held:
                line, held = held.split(b"\n", 1)
                lines.append(line.decode("utf-8", "replace"))
    finally:
        link.close()


def main(arguments=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("band", choices=sorted(BANDS), help="2.4 or 5 (GHz)")
    parser.add_argument("out", help="the file to write, for spectrum_report.py")
    parser.add_argument("--seconds", type=float, default=180, help="how long to sweep (180)")
    parser.add_argument("--amp", action="store_true",
                        help="5 GHz only: the amplifier on. Only with the HackRF six feet or more from the nodes and the handhelds")
    parser.add_argument("--port", help="the handheld's serial port, to read the count of node reports beside the sweep")
    args = parser.parse_args(arguments)
    try:
        run = command(args.band, args.out, args.amp)
    except ValueError as problem:
        parser.error(str(problem))

    stop, lines, listener = threading.Event(), [], None
    if args.port:
        listener = threading.Thread(target=listen, args=(args.port, stop, lines), daemon=True)
        listener.start()
        time.sleep(1.0)
    print("Sweeping %s GHz for %.0f s, the amplifier %s. Receive only." % (
        args.band, args.seconds, "on" if args.amp else "off"), flush=True)
    code = 0
    said = tempfile.TemporaryFile(mode="w+")  # hackrf_sweep says a line a second: not into a pipe.
    try:
        sweep = subprocess.Popen(run, stdout=subprocess.DEVNULL, stderr=said)
        try:
            sweep.wait(timeout=args.seconds)
            # It ended by itself before its time: no HackRF, or one that would not start.
            said.seek(0)
            print("hackrf_sweep stopped early: %s" % (said.read().strip().splitlines() or ["no word"])[-1])
            code = 1
        except subprocess.TimeoutExpired:
            sweep.send_signal(signal.SIGINT)
            try:
                sweep.wait(timeout=10)
            except subprocess.TimeoutExpired:
                sweep.kill()
    finally:
        # The node lines are those heard while it swept, ten seconds apart: the first and
        # the last stand a little inside the sweep's own minutes.
        stop.set()
        if listener:
            listener.join(timeout=2)
        if args.amp:
            off = subprocess.run(amplifier_off(), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            print("The amplifier is switched off again." if off.returncode == 0
                  else "THE AMPLIFIER MAY STILL BE ON: the sweep that names it off did not run.")
            code = code or off.returncode
    if code == 0:
        print("Written: %s" % args.out)
    if args.port:
        print(summary(node_lines(lines)))
    return code


if __name__ == "__main__":
    sys.exit(main())
