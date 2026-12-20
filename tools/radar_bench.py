#!/usr/bin/env python3
"""Estimate a local RSSI gradient from one receiver, target and channel."""

import argparse
import csv
import math
from collections import defaultdict
from statistics import median


def fit(stops):
    """Fit RSSI = intercept + east*gx + north*gy to stop medians."""
    if len(stops) < 3:
        return None
    centers = [sum(axis) / len(stops) for axis in zip(*stops)]
    ee = nn = en = er = nr = 0.0
    for east, north, rssi in stops:
        east -= centers[0]
        north -= centers[1]
        rssi -= centers[2]
        ee += east * east
        nn += north * north
        en += east * north
        er += east * rssi
        nr += north * rssi
    det = ee * nn - en * en
    if det <= 1e-6 * (ee + nn)**2:
        return None
    gx = (nn * er - en * nr) / det
    gy = (ee * nr - en * er) / det
    strength = math.hypot(gx, gy)
    if strength < 1e-9:
        return None
    return math.degrees(math.atan2(gx, gy)) % 360, strength


def angular_error(estimate, reference):
    return abs((estimate - reference + 180) % 360 - 180)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("csv_path", help="CSV with run,east_m,north_m,rssi_dbm")
    parser.add_argument("--bearing", type=float, required=True,
                        help="Surveyed bearing clockwise from north")
    args = parser.parse_args()
    if not math.isfinite(args.bearing):
        parser.error("bearing must be finite")
    runs = defaultdict(lambda: defaultdict(list))
    with open(args.csv_path, newline="", encoding="utf-8") as source:
        for row in csv.DictReader(source):
            east, north, rssi = (float(row[key]) for key in
                                 ("east_m", "north_m", "rssi_dbm"))
            if not all(map(math.isfinite, (east, north, rssi))) or not -127 <= rssi <= 0:
                parser.error("invalid coordinates or RSSI")
            runs[row["run"]][east, north].append(rssi)
    angles = []
    for run, samples in runs.items():
        stops = [(east, north, median(values))
                 for (east, north), values in samples.items()]
        estimate = fit(stops)
        if estimate is None:
            print(f"{run}: no estimate ({len(stops)} stops)")
            continue
        bearing, strength = estimate
        angles.append(bearing)
        print(f"{run}: {bearing:.1f} deg, error {angular_error(bearing, args.bearing):.1f} deg, "
              f"gradient {strength:.2f} dB/m, {len(stops)} stops")

    print(f"Usable runs: {len(angles)}/{len(runs)}")
    if angles:
        errors = [angular_error(angle, args.bearing) for angle in angles]
        print(f"Median error: {median(errors):.1f} deg; worst: {max(errors):.1f} deg")
    if len(angles) >= 2:
        spread = max(angular_error(a, b) for i, a in enumerate(angles) for b in angles[i+1:])
        print(f"Largest repeat disagreement: {spread:.1f} deg")


if __name__ == "__main__":
    main()
