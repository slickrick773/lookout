"""Score one fresh-boot channel-6 camping or staggered trial with three scanners."""
import argparse
from collections import defaultdict
from contextlib import ExitStack
import json
import select
import statistics
import time

import serial

SCANNERS = ("A", "C", "D")
CHANNELS = (set(range(2, 14)) | set(range(36, 65, 4)) |
            set(range(100, 145, 4)) | set(range(149, 166, 4)))


def measure_gaps(visits, start, end):
    merged = defaultdict(list)
    for role in SCANNERS:
        stream = visits[role]
        pairs = list(zip(stream, stream[1:]))
        if not pairs or any(b[0] != a[0] + 1 for a, b in pairs):
            raise ValueError(f"Incomplete visit sequence on {role}")
        # VISIT prints after completion. The next device start is the nearest
        # reference to this host timestamp when the node scans back-to-back.
        offset = statistics.median(a[3] - b[1] for a, b in pairs)
        for _, uptime, channel, _ in stream:
            merged[channel].append(offset + uptime)
    if set(merged) != CHANNELS:
        raise ValueError("Missing channel visits")
    gaps = {}
    for channel, times in merged.items():
        times.sort()
        if times[0] > start or times[-1] < end:
            raise ValueError(f"Visits on channel {channel} did not bracket the trial")
        gaps[channel] = round(max(b-a for a, b in zip(times, times[1:])
                                  if b >= start and a <= end), 3)
    return gaps


def trial(ports, mode, trace=None):
    role_for = {port: role for role, port in ports.items()}
    buffers = defaultdict(bytes)

    def events(seconds):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            for port in select.select(list(role_for), [], [], 0.04)[0]:
                stamp = time.monotonic()
                role = role_for[port]
                buffers[role] += port.read(32000)
                while b'\n' in buffers[role]:
                    raw, buffers[role] = buffers[role].split(b'\n', 1)
                    line = raw.decode(errors="replace").strip()
                    if trace and line.startswith(("VISIT,", "NR1,", "PULSE,", "OFFER,",
                                                  "WIFI_BENCH,", "FLEET,", "LATENCY,")):
                        trace.write(f"{stamp:.6f} {role} {line}\n")
                    yield stamp, role, line

    def command(role, data, acknowledgement):
        ports[role].write(data)
        for _, source, line in events(7):
            if role == source and line.startswith(acknowledgement):
                return
        raise RuntimeError(f"Missing {role} acknowledgement for {data!r}")

    command("C", b"MODE,0\n", "MODE,0")
    command("TX", b"p", "WIFI_BENCH,started=1,channel=6,")
    for _ in events(12):
        pass
    ownership = {r: set() for r in SCANNERS}
    for _, role, line in events(9):
        if role in ownership and line.startswith("VISIT,"):
            ownership[role].add(int(line.split(",")[3]))
    if set.union(*ownership.values()) != CHANNELS:
        raise ValueError("Incomplete initial coverage")
    sizes = sorted(map(len, ownership.values()))
    if mode == "camp":
        if sizes != [1, 18, 18] or {6} not in ownership.values():
            raise ValueError(f"Unexpected camping assignment {ownership}")
    elif sizes not in ([12, 13, 14], [13, 13, 13]) or any(6 not in s for s in ownership.values()):
        raise ValueError(f"Unexpected staggered assignment {ownership}")

    run = int(time.time())
    for role in SCANNERS:
        command(role, f"START,{run}\n".encode(), f"NR1,1,{run},2,")
    visits = defaultdict(list)
    received = 0
    matched = set()
    frame = None

    def record(stamp, role, line):
        nonlocal received, frame
        if role in SCANNERS and line.startswith("VISIT,"):
            _, sequence, start_ms, channel, ok = line.split(",")
            if ok != "1":
                raise ValueError(f"Failed scan on {role}")
            visits[role].append((int(sequence), int(start_ms) / 1000, int(channel), stamp))
        elif role == "H":
            if line.startswith("FLEET,received="):
                received = int(line.split("=")[1])
            elif line.startswith("FLEET,matched="):
                matched.add(int(line.split("=")[1]))
            elif line.startswith("LATENCY,display_ms=") and frame is None:
                frame = stamp

    for event in events(9):
        record(*event)
    start = end = first_offer = None
    offered = 0
    ports["TX"].write(b"l")
    for stamp, role, line in events(135):
        record(stamp, role, line)
        if role != "TX":
            continue
        if line.startswith("WIFI_BENCH,started=1,channel=6,load=1"):
            start = stamp
        elif line.startswith("OFFER,first="):
            first_offer = stamp
        elif start and line.startswith("PULSE,"):
            offered = int(line.split("offered=")[1])
        elif start and line.startswith("WIFI_BENCH,live=0,") and "error=0," in line:
            if int(line.split("elapsed_ms=")[1]) >= 120000:
                end = stamp
                break
    if None in (start, end, first_offer) or offered != (1 << 20)-1:
        raise ValueError("Incomplete transmitter schedule")
    for event in events(9):
        record(*event)
    masks = {}
    for role in SCANNERS:
        ports[role].write(f"FREEZE,{run}\n".encode())
    for _, role, line in events(8):
        if role in SCANNERS and line.startswith(f"NR1,1,{run},3,"):
            masks[role] = int(line.split(",")[4])
        if len(masks) == 3:
            break
    if len(masks) != 3:
        raise ValueError("Missing scanner readback")
    caught = masks["A"] | masks["C"] | masks["D"]
    if received & ~caught or any((received & (1 << ordinal)) == 0 for ordinal in matched):
        raise ValueError("Handheld evidence and scanner masks disagree")
    gaps = measure_gaps(visits, start, end)
    return dict(mode=mode, accepted=20, caught=caught.bit_count(), delivered=received.bit_count(),
                matched=len(matched), masks=masks, gaps=gaps, matched_ordinals=sorted(matched),
                first_frame_after_first_offer_s=None if frame is None else round(frame-first_offer, 3),
                other_worst_s=max(v for ch, v in gaps.items() if ch != 6))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    roles = (*SCANNERS, "TX", "H")
    for role in roles:
        parser.add_argument("--" + role, required=True, metavar="PORT")
    parser.add_argument("--mode", choices=("camp", "stagger"), required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--trace", help="New count-only serial event file")
    args = parser.parse_args()
    if len({getattr(args, r) for r in roles}) != len(roles):
        parser.error("Each board needs its own data port")
    with ExitStack() as stack:
        out = stack.enter_context(open(args.output, "x", encoding="utf-8"))
        trace = stack.enter_context(open(args.trace, "x", encoding="utf-8")) if args.trace else None
        ports = {r: stack.enter_context(serial.Serial(getattr(args, r), 115200,
                                                      timeout=0, exclusive=True)) for r in roles}
        try:
            result = trial(ports, args.mode, trace)
            json.dump(result, out, indent=2)
            out.write("\n")
        finally:
            ports["TX"].write(b"0")


if __name__ == "__main__":
    main()
