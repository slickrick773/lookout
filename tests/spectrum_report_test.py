"""The spectrum report (tools/spectrum_report.py) on a made-up sweep and a made-up channels file."""
from pathlib import Path
import contextlib
import importlib.util
import io
import sys
import tempfile
sys.dont_write_bytecode = True

root = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("spectrum", root / "tools/spectrum_report.py")
spectrum = importlib.util.module_from_spec(spec)
spec.loader.exec_module(spectrum)

assert spectrum.wifi_centre(1) == 2412 and spectrum.wifi_centre(6) == 2437 and spectrum.wifi_centre(13) == 2472
assert spectrum.wifi_centre(36) == 5180 and spectrum.wifi_centre(165) == 5825


def level(mhz, sweep):
    """Quiet at -70. Channel 6 carries something in half the sweeps, channel 1 in a fifth,
    Bluetooth's channel 39 in a tenth."""
    if 2427 <= mhz < 2447 and sweep % 2 == 0:
        return -40.0
    if 2402 <= mhz < 2422 and sweep % 5 == 0:
        return -45.0
    if 2479 <= mhz < 2481 and sweep % 10 == 0:
        return -50.0
    return -70.0


with tempfile.TemporaryDirectory(prefix="lookout-spectrum-test-") as temp:
    temp = Path(temp)
    sweep = temp / "sweep.csv"
    with open(sweep, "w") as out:
        # The time changes within a sweep, as it does in a real file, and the stretches of
        # spectrum do not come in order: a sweep is told by a stretch coming round again.
        order = list(range(2400, 2500, 10)) + list(range(2405, 2500, 10))
        for n in range(200):
            for at, low in enumerate(order):
                stamp = "2026-01-01, 00:%02d:%02d.%06d" % (n // 60, n % 60, at // 4)
                out.write("%s, %d, %d, 1000000.00, 20, %s\n" % (
                    stamp, low * 1000000, (low + 5) * 1000000,
                    ", ".join("%.2f" % level(low + i, n) for i in range(5))))
        out.write("a line that is not a sweep\n")
    sweeps = spectrum.read_sweeps(sweep)
    assert len(sweeps) == 200 and "Wi-Fi 36" not in sweeps[0] and "Wi-Fi 6" in sweeps[0]
    seen = spectrum.spectrum(sweeps)
    assert abs(seen["Wi-Fi 6"]["busy"] - 0.5) < 0.01 and abs(seen["Wi-Fi 1"]["busy"] - 0.2) < 0.01
    assert seen["Wi-Fi 11"]["busy"] == 0 and abs(seen["Bluetooth 39"]["busy"] - 0.1) < 0.01
    assert seen["Bluetooth 38"]["busy"] == 0 and round(seen["Wi-Fi 11"]["floor"]) == -70
    # A channel that is never quiet has no quiet level: it reads as not busy, with a high floor.
    always = [{"Wi-Fi 1": -40.0} for _ in range(50)]
    assert spectrum.spectrum(always)["Wi-Fi 1"]["busy"] == 0.0 and spectrum.spectrum(always)["Wi-Fi 1"]["floor"] == -40.0

    channels = temp / "lookout_channels_001.csv"
    header = "uptime_ms,node,live_nodes,channel,listened_ms,frames,strongest_dbm,networks,scan_attempts_total,zero_ap_scans_total,aps_returned_total\n"
    with open(channels, "w") as out:
        out.write(header)
        for tick in range(1, 4):
            out.write("%d,0200AA,1,1,3000,40,-52,3,,,\n" % (tick * 10000))
            out.write("%d,0200AA,1,6,3000,0,,0,,,\n" % (tick * 10000))
            out.write("%d,0200AA,1,11,3000,5,-80,0,,,\n" % (tick * 10000))
            out.write("%d,0200AA,1,36,3000,9,-60,1,,,\n" % (tick * 10000))
    ours = spectrum.read_channels(channels)
    assert ours[1] == {"listened_ms": 9000, "frames": 120, "networks": 9, "strongest": -52}
    assert ours[6]["frames"] == 0 and ours[6]["strongest"] is None
    assert spectrum.read_channels(channels, last_s=10)[1]["frames"] == 40

    text = io.StringIO()
    assert spectrum.report(sweep, channels, out=text) == 0
    text = text.getvalue()
    assert "Sweeps: 200." in text and "Wi-Fi 36" not in text
    assert "Wi-Fi 6 (busy 50 %, listened 9 s, nothing counted)" in text
    assert "Wi-Fi 3 (busy 60 %, no node was asked for it)" in text and "overlap" in text
    assert "under 1 % of its sweeps: channels 11." in text
    assert "0200AA" not in text
    alone = io.StringIO()
    assert spectrum.report(sweep, out=alone) == 0 and "Listened" not in alone.getvalue()
    empty = temp / "empty.csv"
    empty.write_text("nothing\n")
    none = io.StringIO()
    assert spectrum.report(empty, out=none) == 1 and "No sweep" in none.getvalue()

    # The count of sweeps over the bar, and a second sweep with the nodes off beside the first.
    assert seen["Wi-Fi 6"]["over"] == 100 and seen["Wi-Fi 1"]["over"] == 40 and seen["Wi-Fi 11"]["over"] == 0
    off = temp / "sweep_nodes_off.csv"
    with open(off, "w") as out:
        # Channel 1's bursts are the rig's: gone with the nodes off. Channel 6's stay.
        for n in range(100):
            for low in range(2400, 2500, 5):
                out.write("2026-01-01, 00:00:00.000000, %d, %d, 1000000.00, 20, %s\n" % (
                    low * 1000000, (low + 5) * 1000000,
                    ", ".join("%.2f" % (-70.0 if low + i < 2422 else level(low + i, n)) for i in range(5))))
    pair = io.StringIO()
    assert spectrum.report(sweep, nodes_off_path=off, out=pair) == 0
    pair = pair.getvalue()
    assert "second sweep of 100 with the nodes powered off" in pair and "Near the top" not in pair
    row = {line.split()[1]: line.split() for line in pair.splitlines() if line.startswith("  Wi-Fi ")}
    assert row["1"][-6:] == ["20", "%", "40", "0", "%", "+20"], row["1"]
    assert row["6"][-6:] == ["50", "%", "100", "50", "%", "+0"], row["6"]

    # The channels file cut to the sweep's own minutes by the count of node reports.
    coverage = temp / "lookout_coverage_001.csv"
    coverage.write_text("uptime_ms,pass,node_frames_total\n5000,1,10\n15000,2,90\n25000,3,200\n35000,4,300\n")
    assert spectrum.window_by_reports(coverage, 90, 200) == (15000, 25000)
    assert spectrum.window_by_reports(coverage, 100, 250) == (15000, 35000)
    assert spectrum.window_by_reports(coverage, 300, 300) is None and spectrum.window_by_reports(empty, 1, 2) is None
    assert spectrum.read_channels(channels, window=(15000, 25000))[1]["frames"] == 40
    cut = io.StringIO()
    with contextlib.redirect_stdout(cut):
        assert spectrum.main([str(sweep), "--channels", str(channels), "--coverage", str(coverage),
                              "--reports", "90", "200"]) == 0
    assert "Lookout's side: 10 s of the channels file" in cut.getvalue() and "13.3" in cut.getvalue()

    # A sweep near the top of the scale is said to be, and the orders are compared.
    loud = temp / "loud.csv"
    with open(loud, "w") as out:
        for n in range(50):
            for low in range(2400, 2500, 5):
                out.write("2026-01-01, 00:00:00.000000, %d, %d, 1000000.00, 20, %s\n" % (
                    low * 1000000, (low + 5) * 1000000, ", ".join("-8.00" if n % 2 else "-60.00" for _ in range(5))))
    top = io.StringIO()
    assert spectrum.report(loud, out=top) == 0 and "Near the top of the scale: 2.4 GHz (50.0 %" in top.getvalue()
    assert spectrum.agreement([(1, 10), (2, 20), (3, 30), (4, 40)]) == 1.0
    assert spectrum.agreement([(1, 40), (2, 30), (3, 20), (4, 10)]) == -1.0
    assert spectrum.agreement([(1, 1), (2, 2), (3, 3)]) is None and spectrum.agreement([(1, 5)] * 4) is None
    # Ties share a rank: 0.5, 0.5, 2, 3 against 0, 1, 2.5, 2.5 is 4 over 4.5.
    assert abs(spectrum.agreement([(1, 1), (1, 2), (2, 3), (3, 3)]) - 4 / 4.5) < 0.001
    assert "agrees" not in text  # Three channels of 2.4 GHz with a count are too few to rank.

# The runner (tools/spectrum_sweep.py): the command for each band and the handheld's node lines.
spec = importlib.util.spec_from_file_location("sweeper", root / "tools/spectrum_sweep.py")
sweeper = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sweeper)
low = sweeper.command("2.4", "out.csv")
assert low[low.index("-f") + 1] == "2400:2500" and low[low.index("-a") + 1] == "0"
assert low[low.index("-l") + 1] == "16" and low[low.index("-g") + 1] == "16"
high = sweeper.command("5", "out.csv", amp=True)
assert high[high.index("-f") + 1] == "5150:5900" and high[high.index("-a") + 1] == "1"
assert high[high.index("-l") + 1] == "40" and high[high.index("-g") + 1] == "32"
assert sweeper.command("5", "out.csv")[sweeper.command("5", "out.csv").index("-a") + 1] == "0"
try:
    sweeper.command("2.4", "out.csv", amp=True)
    raise AssertionError("the amplifier on 2.4 GHz was taken")
except ValueError:
    pass
quiet = sweeper.amplifier_off()
assert quiet[quiet.index("-a") + 1] == "0" and quiet[quiet.index("-N") + 1] == "1"
heard = sweeper.node_lines(["BLE,from_nodes=3,with_nodes=1", "NODES,live=12,hellos=40,reports=2833,networks=9",
                            "NODES,bluetooth,nodes=2", "NODES,switch=1,link=1", "junk",
                            "NODES,live=11,hellos=80,reports=6232,networks=30\r"])
assert heard == [(12, 2833), (11, 6232)]
assert "--reports 2833 6232" in sweeper.summary(heard) and "11 to 12 at 2 lines" in sweeper.summary(heard)
assert "node link is off" in sweeper.summary([]) and "restarted" in sweeper.summary([(12, 500), (12, 20)])

print("spectrum report: busy share by channel from a made-up sweep, beside a made-up channels file, with the nodes off, and the runner's commands")
