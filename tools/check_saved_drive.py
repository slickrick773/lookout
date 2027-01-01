"""Check the selected Lookout CSV and GPX locally and report counts only."""
import argparse
import csv
import sys
import xml.etree.ElementTree as ET
from pathlib import Path


def count_sightings(path):
    counts = {"WIFI": 0, "BLE": 0, "BT": 0}
    # Radio names can contain non-UTF-8 bytes. Only the ASCII column names
    # and Type matter for the dashboard comparison.
    with path.open(encoding="utf-8-sig", errors="surrogateescape", newline="") as source:
        rows = csv.reader(source, strict=True)
        if next(rows, [])[:1] != ["WigleWifi-1.6"]:
            raise ValueError("CSV missing the WiGLE header")
        columns = next(rows, [])
        if columns.count("Type") != 1 or "MAC" not in columns:
            raise ValueError("CSV missing the recording columns")
        kind = columns.index("Type")
        for row in rows:
            if len(row) != len(columns) or row[kind] not in counts:
                raise ValueError(f"incomplete or unknown CSV row at line {rows.line_num}")
            counts[row[kind]] += 1
    return counts


def count_track_points(path):
    ns = "{http://www.topografix.com/GPX/1/1}"
    stack = []
    points = 0
    with path.open("rb") as source:
        for event, element in ET.iterparse(source, events=("start", "end")):
            if event == "start":
                if not stack and element.tag != ns + "gpx":
                    raise ValueError("track missing the GPX 1.1 root")
                stack.append(element)
                continue
            if element.tag == ns + "trkpt" and [e.tag for e in stack] == [
                ns + "gpx", ns + "trk", ns + "trkseg", ns + "trkpt"
            ]:
                points += 1
            stack.pop()
            if stack:
                stack[-1].remove(element)
    if not points:
        raise ValueError("GPX has no track points")
    return points


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("csv", type=Path, help="Wardrive file shown under Saved")
    parser.add_argument("gpx", type=Path, help="Track file shown under Saved (number may differ)")
    parser.add_argument("--wifi", type=int, help="Wi-Fi rows shown on the saved dashboard")
    parser.add_argument("--ble", type=int, help="BLE rows shown on the saved dashboard")
    args = parser.parse_args()
    okay = True
    try:
        counts = count_sightings(args.csv)
        print(f"CSV: Wi-Fi rows {counts['WIFI']}, BLE rows {counts['BLE']}, Bluetooth Classic rows {counts['BT']}")
        counts["BLE"] += counts["BT"]      # The dashboard counts both as one.
        for kind, expected in (("WIFI", args.wifi), ("BLE", args.ble)):
            if expected is not None and counts[kind] != expected:
                print(f"{kind} count differs: dashboard {expected}, card {counts[kind]}", file=sys.stderr)
                okay = False
    except (OSError, csv.Error, ValueError) as exc:
        print(f"CSV check failed: {exc}", file=sys.stderr)
        okay = False
    try:
        print(f"GPX: closed XML, {count_track_points(args.gpx)} track points")
    except (OSError, ET.ParseError, ValueError) as exc:
        print(f"GPX check failed: {exc}", file=sys.stderr)
        okay = False
    return 0 if okay else 1


if __name__ == "__main__":
    sys.exit(main())
