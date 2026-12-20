"""Check observed three-scanner assignments against the ordinary channel partition."""
import argparse
from collections import defaultdict
from contextlib import ExitStack
import select
import time

import serial


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for role in "ACDEF":
        parser.add_argument("--" + role, required=True, metavar="PORT")
    args = vars(parser.parse_args())
    if len(set(args.values())) != len(args):
        parser.error("Each board needs its own port")
    with ExitStack() as stack:
        ports = {r: stack.enter_context(serial.Serial(p, 115200, timeout=0, exclusive=True))
                 for r, p in args.items()}
        roles = {p: r for r, p in ports.items()}
        buffers = defaultdict(bytes)

        def events(seconds):
            end = time.monotonic() + seconds
            while time.monotonic() < end:
                for port in select.select(list(roles), [], [], 0.1)[0]:
                    role = roles[port]
                    buffers[role] += port.read(65536)
                    while b'\n' in buffers[role]:
                        line, buffers[role] = buffers[role].split(b'\n', 1)
                        yield role, line.decode(errors="replace").strip()

        def command(role, cmd, acknowledgement):
            ports[role].write(cmd)
            for source, line in events(6):
                if source == role and line.startswith(acknowledgement):
                    return
            raise RuntimeError(f"Missing acknowledgement from {role}")

        def transmit(role, on):
            ch = 6 if role == "E" else 9
            ack = f"WIFI_BENCH,started=1,channel={ch}," if on else "WIFI_BENCH,live=0"
            command(role, b'p' if on else b'0', ack)

        def read_visits(settle):
            for _ in events(settle):
                pass
            channels = {r: set() for r in "ACD"}
            for role, line in events(10):
                if role in channels and line.startswith("VISIT,"):
                    _, _, _, channel, ok = line.split(",")
                    if ok != "1":
                        raise RuntimeError(f"Scan failed on {role}")
                    channels[role].add(int(channel))
            return channels

        def check(label, expected, settle):
            observed = read_visits(settle)
            if any(observed[r] != ordinary[r] | expected for r in observed):
                raise RuntimeError(f"{label}: unexpected channel sets {observed}")
            print(f"{label} passed during seconds {settle}–{settle+10}", flush=True)

        try:
            command("C", b"MODE,0\n", "MODE,0")
            for role in "EF":
                transmit(role, False)
            ordinary = read_visits(20)
            expected_pool = set(range(2, 14)) | set(range(36, 65, 4)) | set(range(100, 145, 4)) | set(range(149, 166, 4))
            if (sorted(map(len, ordinary.values())) != [12, 12, 13] or
                    set.union(*ordinary.values()) != expected_pool):
                raise RuntimeError("Ordinary sweep coverage incomplete")
            transmit("E", True)
            check("six only", {6}, 10)
            transmit("F", True)
            check("both active", {6, 9}, 10)
            transmit("F", False)
            check("back to six", {6}, 23)
            transmit("E", False)
            transmit("F", True)
            check("move from six to nine", {9}, 23)
            transmit("F", False)
            check("silence", set(), 24)
        finally:
            for role in "EF":
                ports[role].write(b'0')


if __name__ == "__main__":
    main()
