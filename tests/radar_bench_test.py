"""Exercise the Radar bench through its CSV entry point."""
import csv
import subprocess
import sys
import tempfile
from pathlib import Path

with tempfile.TemporaryDirectory() as directory:
    path = Path(directory) / "stops.csv"
    with path.open("w", newline="") as out:
        rows = csv.writer(out)
        rows.writerow(["run", "east_m", "north_m", "rssi_dbm"])
        for name, east_gain, north_gain in [
            ("east", 2, 0), ("north", 0, 2), ("flat", 0, 0)
        ]:
            for east, north in [(-1, 0), (1, 0), (0, -1), (0, 1)]:
                rows.writerow([name, east, north, -60 + east_gain*east + north_gain*north])
        for east in range(3):
            rows.writerow(["line", east, 0, -60 + east])
    report = subprocess.check_output(
        [sys.executable, "tools/radar_bench.py", str(path), "--bearing", "90"], text=True)
    assert "Usable runs: 2/4" in report
    assert "Median error: 45.0 deg; worst: 90.0 deg" in report
    assert "Largest repeat disagreement: 90.0 deg" in report
    assert "flat: no estimate" in report and "line: no estimate" in report
