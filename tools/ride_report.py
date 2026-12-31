#!/usr/bin/env python3
"""Report one ride from a Lookout card, beside a phone's log if there is one. Counts only.

usage: ride_report.py CARD [--drive N ...] [--phone LOG.csv]
                           [--coverage FILE] [--nodes FILE] [--channels FILE] [--each-channel]

CARD is the card (the folder holding `Lookout`) or the `Lookout` folder itself. The drives are
the ones named, or with a phone's log the ones recorded while it ran, or else the last one.

What it prints, a drive at a time and then together:
  - Wi-Fi networks by channel group, Lookout beside the phone, and how many each had alone;
  - Bluetooth addresses, Lookout beside the phone, and how many of Lookout's the phone's log held,
    in the drive's time and in the phone's whole log;
  - the network names Lookout heard both open and locked, how many of them had an open and a
    locked one by the same maker, and how many were open from two addresses within ten minutes:
    neither kind is told as an EVIL TWIN;
  - the recording: nodes live, phone connected, fix, card errors, rows refused for room, and
    what the handheld handed the phone of Bluetooth;
  - each node's link: delivered, not delivered, retries, queue drops, networks a channel
    visit had no room to return, restarts;
  - where the nodes' channel visits went, and networks returned a visit.

Bluetooth in the phone's log is not all the handheld's: the phone's app may collect on its
own. An address in both files is one the handheld handed over, so that count is the one to
read; the phone's own total is not.

It prints no network name, no address heard on the air and no position. Nodes are named as
the nodes file names them: they are our own boards, not what was heard.

How the pieces are matched. A network's channel is the one it was strongest on, in each file
alone. A phone row belongs to a drive when its time is within the drive's first and last
sighting, half a minute either side. The coverage, nodes and channels files carry the
handheld's uptime, not the time of day, so a drive is matched to the stretch of recording in
the coverage file nearest its length; the report says how far apart the two lengths are, and
a match more than a minute out is called out. The newest file of each kind, by its date, is taken
unless one is named, which is wrong for an old drive: name them then.

Matches are counted from the match log, by the list's own labels: how many rows, how many
addresses, and how many addresses a minute were told to the owner. A label is the list's
word for a kind or a maker, not a name heard. The newest match log is taken unless one is
named, as with the other files.

--flagged FILE takes what another tool raised on the ride, one address a line (anything after
the address is a note and is not read). Each is set against the drives' sightings, every
match log on the card and the phone's log, and told by its line number, not its address.
A flagged address Lookout never heard was never tried against the list; one it heard and
did not log is the list's to answer.
"""
import argparse
import collections
import csv
import datetime
import re
import sys
from pathlib import Path

GROUPS = ["2.4 GHz channel 1", "2.4 GHz channel 6", "2.4 GHz channel 11", "2.4 GHz other",
          "5 GHz 36-48", "5 GHz 52-64", "5 GHz 100-144", "5 GHz 149-177"]
BLUETOOTH = ("BLE", "BT")
MARGIN = datetime.timedelta(seconds=30)
COMMON = datetime.timedelta(minutes=10)     # As src/twin_watch.h has it (commonMs).
ADDRESS = re.compile("(?:[0-9a-f]{2}:){5}[0-9a-f]{2}")
STAMP = "%Y-%m-%d %H:%M:%S"


def group(channel):
    if channel <= 14:
        return "2.4 GHz channel %d" % channel if channel in (1, 6, 11) else "2.4 GHz other"
    if channel <= 48:
        return "5 GHz 36-48"
    if channel <= 64:
        return "5 GHz 52-64"
    if channel <= 144:
        return "5 GHz 100-144"
    return "5 GHz 149-177"


def number(row, key):
    try:
        return int(row.get(key) or 0)
    except ValueError:
        return 0


class Sightings:
    """One WiGLE file, or part of one: its Wi-Fi networks, its Bluetooth addresses and what else it holds."""

    def __init__(self):
        self.networks = {}          # address -> [channel at its strongest, strongest signal, rows]
        self.devices = collections.Counter()   # Bluetooth address -> rows
        self.kinds = collections.Counter()
        self.open = collections.defaultdict(list)      # network name -> (time, address) of each row that had it open
        self.locked = collections.defaultdict(set)     # network name -> addresses that had it locked
        self.bad = 0
        self.first = self.last = None

    def add(self, kind, address, channel, signal, when, name="", is_open=False):
        self.kinds[kind] += 1
        if when is not None:
            self.first = when if self.first is None or when < self.first else self.first
            self.last = when if self.last is None or when > self.last else self.last
        if kind in BLUETOOTH:
            self.devices[address] += 1
        # A row written badly can have a damaged address. It has no maker to compare, so it is left out of the names.
        if kind == "WIFI" and name and when is not None and ADDRESS.fullmatch(address):
            if is_open:
                self.open[name].append((when, address))
            else:
                self.locked[name].add(address)
        if kind != "WIFI" or channel is None:
            return
        held = self.networks.get(address)
        if held is None:
            self.networks[address] = [channel, signal, 1]
        else:
            held[2] += 1
            if signal > held[1]:
                held[0], held[1] = channel, signal

    def merged(self, other):
        both = Sightings()
        for part in (self, other):
            both.kinds.update(part.kinds)
            both.devices.update(part.devices)
            both.bad += part.bad
            for name, heard in part.open.items():
                both.open[name] += heard
            for name, addresses in part.locked.items():
                both.locked[name] |= addresses
            for when in (part.first, part.last):
                if when is not None:
                    both.first = when if both.first is None or when < both.first else both.first
                    both.last = when if both.last is None or when > both.last else both.last
            for address, (channel, signal, rows) in part.networks.items():
                held = both.networks.get(address)
                if held is None:
                    both.networks[address] = [channel, signal, rows]
                else:
                    held[2] += rows
                    if signal > held[1]:
                        held[0], held[1] = channel, signal
        return both

    def by_group(self, addresses=None):
        counts = collections.Counter()
        for address in (self.networks if addresses is None else addresses):
            counts[group(self.networks[address][0])] += 1
        return counts


def rows_of(path):
    """Each row of a WiGLE file as (kind, address, channel, signal, time, name, open), or None for a bad one."""
    with open(path, encoding="utf-8-sig", errors="surrogateescape", newline="") as source:
        rows = csv.reader(source)
        if next(rows, [])[:1] != ["WigleWifi-1.6"]:
            raise ValueError("%s: not a WiGLE file" % Path(path).name)
        columns = next(rows, [])
        try:
            at = {name: columns.index(name) for name in ("MAC", "SSID", "AuthMode", "FirstSeen", "Channel", "RSSI", "Type")}
        except ValueError:
            raise ValueError("%s: a column is missing" % Path(path).name)
        for row in rows:
            if len(row) != len(columns):
                yield None
                continue
            try:
                when = datetime.datetime.strptime(row[at["FirstSeen"]], STAMP)
            except ValueError:
                when = None
            try:
                channel, signal = int(row[at["Channel"]]), int(float(row[at["RSSI"]]))
            except ValueError:
                channel = signal = None
            name, security = row[at["SSID"]], row[at["AuthMode"]]
            yield (row[at["Type"]], row[at["MAC"]].lower(), channel, signal, when, name,
                   not re.search("WEP|WPA|RSN|SAE|OWE|PSK", security))


def read_sightings(path):
    held = Sightings()
    for row in rows_of(path):
        if row is None:
            held.bad += 1
        else:
            held.add(*row)
    return held


def read_phone(path, drives):
    """The phone's log shared out among the drives by time; the rest is counted as outside."""
    parts = [Sightings() for _ in drives]
    outside = Sightings()
    for row in rows_of(path):
        if row is None:
            outside.bad += 1
            continue
        when = row[4]
        for part, drive in zip(parts, drives):
            if when is not None and drive.first - MARGIN <= when <= drive.last + MARGIN:
                part.add(*row)
                break
        else:
            outside.add(*row)
    return parts, outside


def recordings(coverage):
    """The stretches of the coverage file with the recording on: (first row, last row, rows)."""
    found, current = [], None
    for row in coverage:
        if row.get("recording") == "1":
            if current is None:
                current = [row, row, []]
            current[1] = row
            current[2].append(row)
        elif current is not None:
            found.append(current)
            current = None
    if current is not None:
        found.append(current)
    return found


def match(drives, stretches):
    """For each drive the stretch nearest its length, none used twice; None where none is left."""
    free = list(range(len(stretches)))
    chosen = []
    for drive in drives:
        seconds = (drive.last - drive.first).total_seconds()
        best = None
        for index in free:
            first, last, _ = stretches[index]
            apart = abs((number(last, "uptime_ms") - number(first, "uptime_ms")) / 1000 - seconds)
            if best is None or apart < best[0]:
                best = (apart, index)
        if best is None:
            chosen.append(None)
        else:
            free.remove(best[1])
            chosen.append((stretches[best[1]], best[0]))
    return chosen


def gained(rows, key):
    """How far a running total rose over these rows; a fall is a restart, counted from nought."""
    total, before = 0, None
    for row in rows:
        now = number(row, key)
        if before is not None:
            total += now - before if now >= before else now
        before = now
    return total


def within(rows, low, high):
    return [row for row in rows if low <= number(row, "uptime_ms") <= high]


def table(out, heading, rows):
    widths = [max(len(str(row[i])) for row in [heading] + rows) for i in range(len(heading))]
    for row in [heading] + rows:
        out.write("  " + "  ".join(str(cell).ljust(widths[i]) if i == 0 else str(cell).rjust(widths[i])
                                   for i, cell in enumerate(row)).rstrip() + "\n")


def spread(rows, key):
    counts = collections.Counter(row.get(key, "") for row in rows)
    return ", ".join("%s in %d" % (value, count) for value, count in sorted(counts.items()))


def networks_part(out, title, ours, phone):
    out.write("\n%s\n" % title)
    if phone is None:
        counts = ours.by_group()
        table(out, ["Wi-Fi networks", "Lookout"],
              [["All", len(ours.networks)]] + [[name, counts[name]] for name in GROUPS])
        return
    mine, theirs = ours.by_group(), phone.by_group()
    table(out, ["Wi-Fi networks", "Lookout", "Phone"],
          [["All", len(ours.networks), len(phone.networks)]] + [[name, mine[name], theirs[name]] for name in GROUPS])
    both = set(ours.networks) & set(phone.networks)
    out.write("  In both %d, only Lookout %d, only the phone %d, either %d.\n" % (
        len(both), len(ours.networks) - len(both), len(phone.networks) - len(both),
        len(ours.networks) + len(phone.networks) - len(both)))
    if phone.networks:
        out.write("  Lookout had %+d %% against the phone.\n" % round(100 * len(ours.networks) / len(phone.networks) - 100))


def bluetooth_part(out, ours, phone, whole=None):
    if phone is None:
        out.write("  Bluetooth addresses: Lookout %d.\n" % len(ours.devices))
        return
    both = set(ours.devices) & set(phone.devices)
    out.write("  Bluetooth addresses: Lookout %d, phone %d. In both %d, only Lookout %d, only the phone %d.\n" % (
        len(ours.devices), len(phone.devices), len(both), len(ours.devices) - len(both), len(phone.devices) - len(both)))
    if ours.devices:
        out.write("  The phone's log held %d %% of Lookout's Bluetooth addresses.\n" % round(100 * len(both) / len(ours.devices)))
    if whole is not None:
        # The phone dates a row when it first had it, which may be before the drive began: a
        # device or a network goes to it once for a connection.
        out.write("  In the phone's whole log, whatever the time: %d of Lookout's %d networks, %d of its %d Bluetooth addresses.\n" % (
            len(set(ours.networks) & set(whole.networks)), len(ours.networks),
            len(set(ours.devices) & set(whole.devices)), len(ours.devices)))


def same_maker(one, other):
    """The first three bytes alike, but for the bit that says an address was made up: as src/twin_watch.h has it."""
    a, b = (bytes.fromhex(address.replace(":", "")[:6]) for address in (one, other))
    return a[0] & 0xFD == b[0] & 0xFD and a[1:] == b[1:]


def common(heard):
    """Whether a name was open from two addresses within ten minutes of each other."""
    last = {}
    for when, address in sorted(heard):
        if any(held != address and when - at < COMMON for held, at in last.items()):
            return True
        last[address] = when
    return False


def names_part(out, ours):
    both = own = shared = 0
    for name, heard in ours.open.items():
        opened = {address for _, address in heard}
        pairs = [(a, b) for a in opened for b in ours.locked.get(name, ()) if a != b]
        if pairs:
            both += 1
            own += any(same_maker(a, b) for a, b in pairs)
            shared += common(heard)
    out.write("  Network names heard both open and locked: %d; of them by the same maker %d, open from two addresses within ten minutes %d.\n" % (
        both, own, shared))


def recording_part(out, stretch):
    first, last, rows = stretch
    out.write("  Recording: %d passes. Nodes live: %s. Phone connected: %s. Fix: %s.\n" % (
        len(rows), spread(rows, "live_nodes"), spread(rows, "phone_connected"), spread(rows, "gps_fix")))
    out.write("  Card: errors %d, restarts %d, rows dropped %d. Node rows refused for room: %d. Feed overflow: %d.\n" % (
        gained(rows, "rec_errors_total"), gained(rows, "rec_restarts_total"), gained(rows, "rec_dropped_rows_total"),
        gained(rows, "node_no_room_total"), gained(rows, "feed_over_total")))
    if "feed_given_total" in first:
        # A sighting that finds the waiting batch full is a repeat turned away, a new network
        # that took a repeat's place, or a new one turned away: only the last is a loss, and
        # a coverage file from before those columns cannot tell them apart.
        full = "found the waiting batch full %d" % gained(rows, "feed_over_total")
        if "feed_over_new_total" in first:
            full += " (new ones turned away %d, took a repeat's place %d)" % (gained(rows, "feed_over_new_total"), gained(rows, "feed_replaced_total"))
        out.write("  Networks to the phone: lines %d, new to it %d, dropped untaken after a minute %d, %s.\n" % (
            gained(rows, "feed_given_total"), gained(rows, "feed_new_total"), gained(rows, "feed_stale_total"), full))
    if "bt_feed_given_total" in first:
        out.write("  Bluetooth to the phone: handed over %d (connectable %d, names over 12 characters %d), turned away for room %d, dropped unheard %d, most waiting %d.\n" % (
            gained(rows, "bt_feed_given_total"), gained(rows, "bt_feed_conn_total"), gained(rows, "bt_feed_long_total"),
            gained(rows, "bt_feed_over_total"), gained(rows, "bt_feed_stale_total"), max(number(row, "bt_feed_waiting") for row in rows)))
    if "internal_free" in first:
        # Internal memory's mark is since the start, not since the recording began.
        out.write("  Memory: internal least free at a pass %d bytes, low mark by the end %d; external low mark %d.\n" % (
            min(number(row, "internal_free") for row in rows), number(last, "internal_low"), number(last, "psram_low")))
        heard = sorted(number(row, "phone_dbm") for row in rows if number(row, "phone_dbm"))
        if heard:
            out.write("  Phone link: signal middle %d dBm, weakest %d, known at %d of %d passes; passes held for memory %d, lines sent again %d.\n" % (
                heard[len(heard) // 2], heard[0], len(heard), len(rows), gained(rows, "phone_held_total"), gained(rows, "phone_retries_total")))


def nodes_part(out, rows):
    by_node = collections.defaultdict(list)
    for row in rows:
        by_node[row.get("node", "")].append(row)
    lines, sums = [], collections.Counter()
    for node in sorted(by_node):
        mine = by_node[node]
        figures = {key: gained(mine, key + "_total") for key in ("delivered", "gave_up", "retries", "dropped", "rows_no_room")}
        over = gained(mine, "scan_over_total") if mine[-1].get("scan_over_total", "") != "" else None
        restarts = gained(mine, "restarts_seen")
        lines.append([node, mine[-1].get("build", ""), figures["delivered"], figures["gave_up"], figures["retries"],
                      "%.0f" % (100 * figures["retries"] / figures["delivered"]) if figures["delivered"] else "-",
                      figures["dropped"], figures["rows_no_room"], "-" if over is None else over, restarts])
        sums.update(figures)
        sums["over"] += over or 0
        sums["restarts"] += restarts
    if not lines:
        out.write("  Nodes: no rows in this stretch.\n")
        return
    lines.append(["all", "", sums["delivered"], sums["gave_up"], sums["retries"],
                  "%.0f" % (100 * sums["retries"] / sums["delivered"]) if sums["delivered"] else "-",
                  sums["dropped"], sums["rows_no_room"], sums["over"], sums["restarts"]])
    table(out, ["Node", "Build", "Delivered", "Not delivered", "Retries", "Per 100", "Queue drops", "No room",
                "Scan over", "Restarts"], lines)


def channels_part(out, rows, each):
    by_slot = collections.defaultdict(list)
    for row in rows:
        by_slot[(row.get("node", ""), number(row, "channel"))].append(row)
    visits, returned = collections.Counter(), collections.Counter()
    for (_, channel), mine in by_slot.items():
        key = channel if each else group(channel)
        visits[key] += gained(mine, "scan_attempts_total")
        returned[key] += gained(mine, "aps_returned_total")
    total = sum(visits.values())
    if not total:
        out.write("  Channels: no visits in this stretch.\n")
        return
    order = sorted(visits) if each else [name for name in GROUPS if visits[name]]
    table(out, ["Channel" if each else "Channels", "Visits", "Share", "Returned", "A visit"],
          [[key, visits[key], "%.1f %%" % (100 * visits[key] / total), returned[key],
            "%.2f" % (returned[key] / visits[key]) if visits[key] else "-"] for key in order]
          + [["all", total, "", sum(returned.values()), "%.2f" % (sum(returned.values()) / total)]])


def newest(folder, pattern):
    """The file written last, by its date on the card: after DELETE OLD LOGS the numbers begin again, below that of the file open then."""
    held = [(int(found.group(1)), path) for path in (folder.iterdir() if folder.is_dir() else ())
            for found in [re.fullmatch(pattern, path.name)] if found]
    return max(held, key=lambda h: (int(h[1].stat().st_mtime), h[0]))[1] if held else None


def higher(path):
    """The names beside `path` with a higher number and an older date, where which is newest rests on the dates alone."""
    number_of = lambda p: int(re.search(r"(\d+)\.csv$", p.name).group(1))
    stem = re.sub(r"\d+\.csv$", "", path.name)
    return sorted(p.name for p in path.parent.iterdir() if re.fullmatch(re.escape(stem) + r"\d+\.csv", p.name) and number_of(p) > number_of(path))


def read_log(path):
    if path is None:
        return None
    with open(path, encoding="utf-8", errors="replace", newline="") as source:
        return list(csv.DictReader(source))


def read_flagged(path):
    """(line number, address) for each line that begins with an address."""
    found = []
    with open(path, encoding="utf-8", errors="replace") as source:
        for at, line in enumerate(source, 1):
            hit = re.match(r"\s*((?:[0-9A-Fa-f]{2}[:-]){5}[0-9A-Fa-f]{2})(?![0-9A-Fa-f])", line)
            if hit:
                found.append((at, hit.group(1).lower().replace("-", ":")))
    return found


TIERS = ("CORROBORATE", "WARN", "ALERT")


def read_matches(folder):
    """Every match log in the folder: address -> the strongest tier written for it."""
    held = {}
    if folder.is_dir():
        for path in sorted(folder.iterdir()):
            if not re.fullmatch(r"skateboard_matches_\d+\.csv", path.name):
                continue
            for row in read_log(path):
                address, tier = (row.get("address") or "").lower(), row.get("tier")
                if address and tier in TIERS and TIERS.index(tier) >= TIERS.index(held.get(address, TIERS[0])):
                    held[address] = tier
    return held


def matches_part(out, rows, minutes):
    """What the list matched in a stretch, by its own labels. No name or address heard."""
    groups, told, marked = {}, set(), set()
    for row in rows:
        tier, address = row.get("tier"), (row.get("address") or "").lower()
        if tier not in TIERS or not address:
            continue
        held = groups.setdefault((-TIERS.index(tier), row.get("list") or "?", row.get("radio") or "?"), [0, set()])
        held[0] += 1
        held[1].add(address)
        (marked if tier == TIERS[0] else told).add(address)
    if not groups:
        out.write("  Matches: none in this stretch.\n")
        return
    out.write("  Matches, by the list's own labels:\n")
    order = sorted(groups, key=lambda key: (key[0], -len(groups[key][1]), key[1], key[2]))
    table(out, ["Label", "Radio", "Tier", "Rows", "Addresses"],
          [[key[1], key[2], TIERS[-key[0]].lower(), groups[key][0], len(groups[key][1])] for key in order])
    out.write("  Told to the owner (warn or alert): %d addresses%s; marked only: %d.\n" % (
        len(told), ", %.1f a minute" % (len(told) / minutes) if minutes > 0 else "", len(marked - told)))


def flagged_part(out, flagged, ours, matches, phone):
    """What another tool raised, against what Lookout heard and logged. Line numbers, no addresses."""
    out.write("\n== Raised by another tool: %d addresses\n" % len(flagged))
    heard = logged = told = 0
    rows = []
    for at, address in flagged:
        kind = "Wi-Fi" if address in ours.networks else "Bluetooth" if address in ours.devices else None
        tier = matches.get(address)
        heard += kind is not None
        logged += tier is not None
        told += tier in ("WARN", "ALERT")
        rows.append([at, "not heard" if kind is None else kind, "-" if tier is None else tier.lower(),
                     "-" if phone is None else "yes" if address in phone.networks or address in phone.devices else "no"])
    table(out, ["Line", "Lookout heard", "Match log", "Phone's log"], rows)
    out.write("  Heard %d of %d; in a match log %d, of them told to the owner (warn or alert) %d.\n" % (
        heard, len(flagged), logged, told))
    missed = sum(1 for row in rows if row[1] != "not heard" and row[2] == "-")
    out.write("  Heard and not logged: %d%s.\n" % (missed, " (the list did not match them)" if missed else ""))
    if any(row[1] == "not heard" and row[2] != "-" for row in rows):
        out.write("  A match log holds an address these drives do not: the match logs are the card's, of every drive.\n")


def report(card, wanted=None, phone=None, coverage=None, nodes=None, channels=None, each=False, out=sys.stdout, flagged=None,
           matches=None):
    card = Path(card)
    home = card / "Lookout" if (card / "Lookout").is_dir() else card
    folders = {}
    if (home / "Drives").is_dir():
        for path in (home / "Drives").iterdir():
            found = re.fullmatch(r"Drive (\d+)", path.name)
            if found and (path / "Sightings.csv").is_file():
                folders[int(found.group(1))] = path / "Sightings.csv"
    if not folders:
        raise ValueError("no drive with sightings under %s" % home.name)
    if wanted:
        missing = [n for n in wanted if n not in folders]
        if missing:
            raise ValueError("no Drive %s on this card" % ", ".join("%03d" % n for n in missing))
        chosen = sorted(wanted)
    elif phone is not None:
        times = [row[4] for row in rows_of(phone) if row is not None and row[4] is not None]
        if not times:
            raise ValueError("the phone's log has no dated row")
        low, high = min(times), max(times)
        chosen = []
        for n in sorted(folders):
            held = read_sightings(folders[n])
            if held.first is not None and held.first <= high and held.last >= low:
                chosen.append(n)
        if not chosen:
            raise ValueError("no drive on this card was recorded while the phone's log ran")
    else:
        chosen = [max(folders)]
    drives = [read_sightings(folders[n]) for n in chosen]
    for n, drive in zip(chosen, drives):
        if drive.first is None:
            raise ValueError("Drive %03d has no dated row" % n)
    parts = outside = whole = None
    if phone is not None:
        parts, outside = read_phone(phone, drives)
        whole = outside
        for part in parts:
            whole = whole.merged(part)

    named = {"coverage": coverage, "nodes": nodes, "channels": channels, "matches": matches}
    coverage = coverage or newest(home / "Logs" / "Coverage", r"lookout_coverage_(\d+)\.csv")
    nodes = nodes or newest(home / "Logs" / "Nodes", r"lookout_nodes_(\d+)\.csv")
    channels = channels or newest(home / "Logs" / "Channels", r"lookout_channels_(\d+)\.csv")
    matches = matches or newest(home / "Logs" / "Alerts", r"skateboard_matches_(\d+)\.csv")
    cover_rows, node_rows, channel_rows, match_rows = read_log(coverage), read_log(nodes), read_log(channels), read_log(matches)
    matched = match(drives, recordings(cover_rows)) if cover_rows is not None else [None] * len(drives)

    out.write("Ride report, counts only.\n")
    for kind, path in (("coverage", coverage), ("nodes", nodes), ("channels", channels), ("matches", matches)):
        out.write("  %s file: %s\n" % (kind, "none found" if path is None else Path(path).name))
        if path is not None and not named[kind] and higher(path):
            out.write("    taken by its date; %s has a higher number. Name the file if that one is meant.\n" % higher(path)[-1])
    for index, (n, drive) in enumerate(zip(chosen, drives)):
        minutes = (drive.last - drive.first).total_seconds() / 60
        out.write("\n== Drive %03d: %s to %s UTC, %.1f minutes, rows %s%s\n" % (
            n, drive.first.strftime(STAMP), drive.last.strftime("%H:%M:%S"), minutes,
            ", ".join("%s %d" % item for item in sorted(drive.kinds.items())),
            ", bad rows %d" % drive.bad if drive.bad else ""))
        part = None if parts is None else parts[index]
        if part is not None and part.first is not None:
            out.write("   Phone in that time: %s to %s, rows %s\n" % (
                part.first.strftime("%H:%M:%S"), part.last.strftime("%H:%M:%S"),
                ", ".join("%s %d" % item for item in sorted(part.kinds.items()))))
        networks_part(out, "Networks", drive, part)
        bluetooth_part(out, drive, part, whole)
        names_part(out, drive)
        out.write("\n")
        if matched[index] is None:
            out.write("  No stretch of recording in the coverage file to match this drive.\n")
            continue
        stretch, apart = matched[index]
        low, high = number(stretch[0], "uptime_ms"), number(stretch[1], "uptime_ms")
        out.write("  Matched to %.1f minutes of recording in the coverage file, %.0f s from the drive's length%s.\n" % (
            (high - low) / 60000, apart, "" if apart <= 60 else ": NOT THIS DRIVE'S, name the right files"))
        recording_part(out, stretch)
        if match_rows is not None:
            out.write("\n")
            matches_part(out, [row for row in match_rows if low <= number(row, "ms") <= high], (high - low) / 60000)
        if node_rows is not None:
            out.write("\n")
            nodes_part(out, within(node_rows, low, high))
        if channel_rows is not None:
            out.write("\n")
            channels_part(out, within(channel_rows, low, high), each)
    if len(drives) > 1:
        ours = drives[0]
        for drive in drives[1:]:
            ours = ours.merged(drive)
        theirs = None
        if parts is not None:
            theirs = parts[0]
            for part in parts[1:]:
                theirs = theirs.merged(part)
        networks_part(out, "== All %d drives together" % len(drives), ours, theirs)
        bluetooth_part(out, ours, theirs)
        names_part(out, ours)
    if outside is not None and (outside.kinds or outside.bad):
        out.write("\nPhone rows outside every drive's time: %d (bad rows %d). They are in no count above.\n" % (
            sum(outside.kinds.values()), outside.bad))
    if flagged is not None:
        ours = drives[0]
        for drive in drives[1:]:
            ours = ours.merged(drive)
        flagged_part(out, read_flagged(flagged), ours, read_matches(home / "Logs" / "Alerts"), whole)


def main(arguments=None):
    parser = argparse.ArgumentParser(description="Report one ride from a Lookout card. Counts only.")
    parser.add_argument("card", help="the card, or its Lookout folder")
    parser.add_argument("--drive", type=int, action="append", help="a drive's number; may be given more than once")
    parser.add_argument("--phone", help="the phone's WiGLE log of the same ride")
    parser.add_argument("--coverage", help="the coverage file, if not the newest")
    parser.add_argument("--nodes", help="the nodes file, if not the newest")
    parser.add_argument("--channels", help="the channels file, if not the newest")
    parser.add_argument("--matches", help="the match log, if not the newest")
    parser.add_argument("--each-channel", action="store_true", help="visits a channel, not a group of channels")
    parser.add_argument("--flagged", help="addresses another tool raised on the ride, one a line")
    given = parser.parse_args(arguments)
    try:
        report(given.card, given.drive, given.phone, given.coverage, given.nodes, given.channels, given.each_channel, flagged=given.flagged,
               matches=given.matches)
    except (OSError, ValueError) as problem:
        sys.exit("ride_report: %s" % problem)


if __name__ == "__main__":
    main()
