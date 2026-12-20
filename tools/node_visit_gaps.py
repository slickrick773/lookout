"""Summarize one scanner's VISIT records clipped to a stable trial interval."""
import argparse
import json
import sys


def summarize(lines):
    previous_sequence = None
    previous_time = {}
    channels = {}
    for line in lines:
        pos = line.find("VISIT,")
        if pos < 0:
            continue
        _, seq, stamp, channel, success = line[pos:].strip().split(",")
        seq, stamp, channel, success = map(int, (seq, stamp, channel, success))
        if previous_sequence is not None and seq != (previous_sequence + 1) % (2**32):
            raise ValueError("missing visit record or scanner restart")
        if success not in (0, 1):
            raise ValueError("invalid scan result")
        previous_sequence = seq
        row = channels.setdefault(channel, dict(visits=0, failures=0, longest_gap_ms=None))
        if not success:
            row["failures"] += 1
            continue
        if channel in previous_time:
            gap = (stamp - previous_time[channel]) % (2**32)
            row["longest_gap_ms"] = max(row["longest_gap_ms"] or 0, gap)
        previous_time[channel] = stamp
        row["visits"] += 1
    if not channels:
        raise ValueError("no visits captured")
    return channels


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=argparse.FileType("r"), nargs="?", default=sys.stdin)
    print(json.dumps(summarize(parser.parse_args().capture), indent=2))
