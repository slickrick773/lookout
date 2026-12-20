#!/usr/bin/env python3
"""Which channels were busy on a HackRF, beside what Lookout's nodes did on them. Counts only.

The HackRF's side is the file `hackrf_sweep` writes, taken at the same place and time as a
handheld with NODES on. `tools/spectrum_sweep.py` runs it with the settings below and reads
the handheld's serial line beside it. One band at a time, for they want different gains
(desk runs on a HackRF Pro with a dual-band antenna, 2026-12-11):

    5 GHz    hackrf_sweep -f 5150:5900 -w 1000000 -a 1 -l 40 -g 32 -r sweep.csv
    2.4 GHz  hackrf_sweep -f 2400:2500 -w 1000000 -a 0 -l 16 -g 16 -r sweep.csv

- 5 GHz wants the amplifier: without it the faint beacons the nodes count do not show. The
  HackRF then stands six feet or more from the nodes and the handhelds: a HackRF One's
  input is rated to -5 dBm and a node inches away is near that before the amplifier.
- 2.4 GHz wants the lower gains: at -l 40 -g 32 the readings reach the top of the scale and
  every channel reads alike. The report says when a sweep is near the top.
- The HackRF keeps its amplifier on between runs unless the next is given -a 0.

Lookout's side is the card's `lookout_channels_NNN.csv`, written whenever nodes report,
recording or not. To take the sweep's own minutes of it, give the coverage file and the
count of node reports at the sweep's start and end (`NODES,live=..,reports=N` on the
handheld's serial line):

    spectrum_report.py sweep.csv --channels lookout_channels_NNN.csv \
        --coverage lookout_coverage_NNN.csv --reports FIRST LAST

The rig is in its own picture: its reports are on channel 1 and each node asks at every
channel it visits. A second sweep at the same place and gains with the nodes powered off
(switching NODES off on the handheld does not silence them) takes that out:

    spectrum_report.py sweep.csv --nodes-off sweep_nodes_off.csv

What a sweep is and is not. It is energy in a band, a moment at a time: the radio stays a
fraction of a millisecond on each 20 MHz step, so "busy" here is the share of those moments
with energy well over the channel's own quiet level, a sample of how much of the time the
channel carried anything. It is not a count of networks, and it cannot tell Wi-Fi from
Bluetooth, a microwave oven or a neighbour's camera. The dB are the HackRF's own, not dBm.
A channel that is never quiet has no quiet level to measure from and reads less busy than
it is: its floor stands out in the table as higher than its neighbours'.
Wi-Fi channels 1 to 13 are 20 MHz wide and 5 MHz apart, so one busy channel shows on four
either side of it. On 5 GHz a channel with many networks may be busy in well under 1 % of
sweeps, so the count of sweeps over the bar is given too. A wide network shows on every
channel it covers, and the nodes count its frames on its first channel only.

Receive only. Nothing here transmits.
"""
import argparse
import collections
import csv
import math
import sys

BUSY_DB = 10.0  # Over the channel's quiet level by this much counts as busy.
QUIET_SHARE = 0.05  # The quiet level is this share of the way up the channel's readings.
ADVERTISING = {37: 2402, 38: 2426, 39: 2480}  # Bluetooth's advertising channels, MHz.
TOP_DB = -10.0  # A reading this high is near the top of hackrf_sweep's scale at 1 MHz bins.
TOP_SHARE = 0.0005  # More than this share of a band's readings that high, and it is said.


def wifi_centre(channel):
    """The centre of a Wi-Fi channel in MHz."""
    if channel == 14:
        return 2484
    return 2407 + 5 * channel if channel <= 13 else 5000 + 5 * channel


WIFI = list(range(1, 14)) + list(range(36, 65, 4)) + list(range(100, 145, 4)) + list(range(149, 178, 4))


def bands():
    """Name, low and high edge in Hz of everything reported on."""
    out = [("Wi-Fi %d" % c, (wifi_centre(c) - 10) * 1e6, (wifi_centre(c) + 10) * 1e6) for c in WIFI]
    out += [("Bluetooth %d" % c, (mhz - 1) * 1e6, (mhz + 1) * 1e6) for c, mhz in sorted(ADVERTISING.items())]
    return out


def read_sweeps(path, top=None):
    """One dictionary a sweep: band name to the mean power in it, in dB. A band the sweep
    did not cover whole is left out of that sweep. `top`, if given, is filled with how many
    readings each of 2.4 GHz and 5 GHz had and how many were near the top of the scale."""
    wanted = bands()
    # A sweep ends when a stretch of spectrum comes round again: the times in the file change
    # within a sweep unless hackrf_sweep was given -n, so they do not mark one.
    sweeps, covered = [], set()
    power = collections.defaultdict(float)
    width = collections.defaultdict(float)

    def close():
        if not covered:
            return
        sweeps.append({name: 10 * math.log10(power[name] / width[name]) for name, low, high in wanted
                       if width[name] >= (high - low) * 0.999 and power[name] > 0})

    with open(path, newline="") as handle:
        for row in csv.reader(handle):
            if len(row) < 7:
                continue
            try:
                low, high, step = float(row[2]), float(row[3]), float(row[4])
                levels = [float(v) for v in row[6:]]
            except ValueError:
                continue
            if step <= 0:
                continue
            if low in covered:
                close()
                covered.clear()
                power.clear()
                width.clear()
            covered.add(low)
            if top is not None:
                mine = top.setdefault("2.4 GHz" if low < 3e9 else "5 GHz", [0, 0])
                mine[0] += len(levels)
                mine[1] += sum(level >= TOP_DB for level in levels)
            for index, level in enumerate(levels):
                a = low + index * step
                b = min(a + step, high)
                for name, band_low, band_high in wanted:
                    shared = min(b, band_high) - max(a, band_low)
                    if shared > 0:
                        power[name] += (10 ** (level / 10)) * shared
                        width[name] += shared
        close()
    return [s for s in sweeps if s]


def at_share(values, share):
    ordered = sorted(values)
    return ordered[min(len(ordered) - 1, int(share * (len(ordered) - 1) + 0.5))]


def spectrum(sweeps, busy_db=BUSY_DB):
    """Band name to its sweeps, quiet level, middle, high end and busy share."""
    out = {}
    for name, _, _ in bands():
        values = [s[name] for s in sweeps if name in s]
        if not values:
            continue
        floor = at_share(values, QUIET_SHARE)
        over = sum(v >= floor + busy_db for v in values)
        out[name] = {"sweeps": len(values), "floor": floor, "middle": at_share(values, 0.5),
                     "high": at_share(values, 0.95), "over": over, "busy": over / len(values)}
    return out


def agreement(pairs):
    """How alike two orders are, -1 to 1 (rank correlation, ties sharing a rank). None for
    fewer than four pairs or when either side is all one value."""
    if len(pairs) < 4:
        return None

    def ranks(values):
        order = sorted(range(len(values)), key=lambda i: values[i])
        out, i = [0.0] * len(values), 0
        while i < len(order):
            j = i
            while j + 1 < len(order) and values[order[j + 1]] == values[order[i]]:
                j += 1
            for k in range(i, j + 1):
                out[order[k]] = (i + j) / 2
            i = j + 1
        return out

    a, b = ranks([p[0] for p in pairs]), ranks([p[1] for p in pairs])
    mean = (len(pairs) - 1) / 2
    spread = math.sqrt(sum((x - mean) ** 2 for x in a) * sum((y - mean) ** 2 for y in b))
    return sum((x - mean) * (y - mean) for x, y in zip(a, b)) / spread if spread else None


def window_by_reports(path, first, last):
    """The handheld's uptime, in ms, between two counts of node reports, from the coverage
    file's running total. None if the file has no such column or no rows."""
    with open(path, newline="") as handle:
        rows = []
        for row in csv.DictReader(handle):
            try:
                rows.append((int(row["uptime_ms"]), int(row["node_frames_total"])))
            except (KeyError, TypeError, ValueError):
                continue
    if not rows:
        return None
    start = max((at for at, total in rows if total <= first), default=rows[0][0])
    end = min((at for at, total in rows if total >= last), default=rows[-1][0])
    return (start, end) if end > start else None


def read_channels(path, last_s=None, window=None):
    """Wi-Fi channel to what Lookout's nodes did there: listened, frames, networks, strongest.
    `window` is a first and last uptime in ms; `last_s` the end of the file, in seconds."""
    with open(path, newline="") as handle:
        rows = list(csv.DictReader(handle))

    def number(row, key):
        try:
            return int(row.get(key) or 0)
        except ValueError:
            return 0

    if window is not None:
        rows = [r for r in rows if window[0] <= number(r, "uptime_ms") <= window[1]]
    elif last_s is not None and rows:
        end = max(number(r, "uptime_ms") for r in rows)
        rows = [r for r in rows if number(r, "uptime_ms") > end - last_s * 1000]
    out = collections.defaultdict(lambda: {"listened_ms": 0, "frames": 0, "networks": 0, "strongest": None})
    for row in rows:
        mine = out[number(row, "channel")]
        for key in ("listened_ms", "frames", "networks"):
            mine[key] += number(row, key)
        if row.get("strongest_dbm"):
            level = number(row, "strongest_dbm")
            mine["strongest"] = level if mine["strongest"] is None else max(mine["strongest"], level)
    return dict(out)


def table(out, heading, rows):
    widths = [max(len(str(r[i])) for r in [heading] + rows) for i in range(len(heading))]
    for row in [heading] + rows:
        out.write("  " + "  ".join(str(v).ljust(widths[i]) if i == 0 else str(v).rjust(widths[i])
                                   for i, v in enumerate(row)).rstrip() + "\n")


def report(sweep_path, channels_path=None, busy_db=BUSY_DB, last_s=None, out=None,
           nodes_off_path=None, window=None):
    out = out or sys.stdout
    top = {}
    sweeps = read_sweeps(sweep_path, top)
    out.write("Spectrum report, counts only. The dB are the HackRF's own, not dBm.\n")
    if not sweeps:
        out.write("  No sweep in the file covers a Wi-Fi channel or a Bluetooth advertising channel.\n")
        return 1
    seen = spectrum(sweeps, busy_db)
    ours = read_channels(channels_path, last_s, window) if channels_path else None
    out.write("  Sweeps: %d. Busy: %g dB or more over the channel's own quiet level; Over: how many sweeps were.\n"
              % (len(sweeps), busy_db))
    if ours is not None and window is not None:
        out.write("  Lookout's side: %.0f s of the channels file, by the count of node reports.\n"
                  % ((window[1] - window[0]) / 1000))
    without = None
    if nodes_off_path:
        off_top = {}
        off = read_sweeps(nodes_off_path, off_top)
        without = spectrum(off, busy_db)
        out.write("  Nodes off: the busy share in a second sweep of %d with the nodes powered off; Rig: the difference, in points.\n"
                  % len(off))
        for group in sorted(off_top):
            if group not in top:
                top[group] = [0, 0]
            top[group] = [top[group][0] + off_top[group][0], top[group][1] + off_top[group][1]]
    out.write("\n")
    heading = ["Channel", "Sweeps", "Quiet", "Middle", "High", "Busy", "Over"]
    if without is not None:
        heading += ["Nodes off", "Rig"]
    if ours is not None:
        heading += ["Listened s", "Frames", "A second", "Networks", "Strongest"]
    rows, missed = [], []
    for name, _, _ in bands():
        if name not in seen:
            continue
        s = seen[name]
        row = [name, s["sweeps"], "%.0f" % s["floor"], "%.0f" % s["middle"], "%.0f" % s["high"],
               "%.0f %%" % (100 * s["busy"]), s["over"]]
        if without is not None:
            if name in without:
                row += ["%.0f %%" % (100 * without[name]["busy"]),
                        "%+d" % round(100 * (s["busy"] - without[name]["busy"]))]
            else:
                row += ["", ""]
        if ours is not None:
            if name.startswith("Wi-Fi"):
                mine = ours.get(int(name.split()[1]))
                if mine is None:
                    row += ["not asked", "", "", "", ""]
                    if s["busy"] >= 0.05:
                        missed.append("%s (busy %.0f %%, no node was asked for it)" % (name, 100 * s["busy"]))
                else:
                    seconds = mine["listened_ms"] / 1000
                    row += ["%.0f" % seconds, mine["frames"],
                            "%.1f" % (mine["frames"] / seconds) if seconds else "-", mine["networks"],
                            "" if mine["strongest"] is None else mine["strongest"]]
                    if s["busy"] >= 0.05 and not mine["frames"] and not mine["networks"]:
                        missed.append("%s (busy %.0f %%, listened %.0f s, nothing counted)"
                                      % (name, 100 * s["busy"], seconds))
            else:
                row += ["", "", "", "", ""]
        rows.append(row)
    table(out, heading, rows)
    high = ["%s (%.1f %% of readings at %g dB or over)" % (group, 100 * at / count, TOP_DB)
            for group, (count, at) in sorted(top.items()) if count and at / count > TOP_SHARE]
    if high:
        out.write("\n  Near the top of the scale: %s. The busy share is not to be trusted there: lower -l and -g.\n"
                  % "; ".join(high))
    if ours is not None:
        out.write("\n")
        if missed:
            out.write("  Busy on the HackRF with nothing from Lookout:\n")
            for line in missed:
                out.write("    %s\n" % line)
            if any(line.split()[1] in ("2", "3", "4", "5", "7", "8", "9", "10", "12", "13") for line in missed):
                out.write("    Channels 1 to 13 overlap: energy on one may be its neighbour's.\n")
        else:
            out.write("  No channel was busy on the HackRF with nothing from Lookout.\n")
        quiet = [c for c in sorted(ours) if ours[c]["frames"] and "Wi-Fi %d" % c in seen
                 and seen["Wi-Fi %d" % c]["busy"] < 0.01]
        if quiet:
            out.write("  Frames on Lookout where the HackRF was busy under 1 %% of its sweeps: channels %s.\n"
                      % ", ".join(str(c) for c in quiet))
        for group, wanted in (("2.4 GHz", lambda c: c <= 14), ("5 GHz", lambda c: c >= 36)):
            pairs = [(seen["Wi-Fi %d" % c]["over"], ours[c]["frames"] / ours[c]["listened_ms"])
                     for c in sorted(ours) if wanted(c) and ours[c]["listened_ms"] and "Wi-Fi %d" % c in seen]
            alike = agreement(pairs)
            if alike is not None:
                out.write("  %s: the HackRF's order of channels against the nodes' frames a second agrees %.2f over %d channels (1 is the same order).\n"
                          % (group, alike, len(pairs)))
    return 0


def main(arguments=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("sweep", help="the file hackrf_sweep wrote")
    parser.add_argument("--channels", help="the card's lookout_channels_NNN.csv of the same stretch")
    parser.add_argument("--busy", type=float, default=BUSY_DB, help="dB over the quiet level that counts as busy")
    parser.add_argument("--last", type=float, metavar="SECONDS",
                        help="take only the end of the channels file, this many seconds of it")
    parser.add_argument("--coverage", help="the card's lookout_coverage_NNN.csv of the same stretch, for --reports")
    parser.add_argument("--reports", type=int, nargs=2, metavar=("FIRST", "LAST"),
                        help="the count of node reports at the sweep's start and end: take those minutes of the channels file")
    parser.add_argument("--nodes-off", help="a second sweep, same place and gains, with the nodes powered off")
    args = parser.parse_args(arguments)
    window = None
    if args.reports:
        if not args.coverage or not args.channels:
            parser.error("--reports wants --coverage and --channels")
        window = window_by_reports(args.coverage, *args.reports)
        if window is None:
            parser.error("the coverage file has no stretch between those counts of node reports")
    return report(args.sweep, args.channels, args.busy, args.last, nodes_off_path=args.nodes_off, window=window)


if __name__ == "__main__":
    sys.exit(main())
