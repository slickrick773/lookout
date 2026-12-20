"""The made-up track from build/gpx-track-test must be a well-formed GPX 1.1 track."""
import subprocess
import xml.etree.ElementTree as ET
from pathlib import Path

root = Path(__file__).resolve().parents[1]
text = subprocess.run([str(root / "build/gpx-track-test")], check=True, capture_output=True, text=True).stdout
ns = {"g": "http://www.topografix.com/GPX/1/1"}
gpx = ET.fromstring(text)
assert gpx.tag == "{%s}gpx" % ns["g"] and gpx.get("version") == "1.1" and gpx.get("creator") == "lookout"
points = gpx.findall("g:trk/g:trkseg/g:trkpt", ns)
assert len(points) == 24, len(points)
lats = [float(p.get("lat")) for p in points]
assert lats == sorted(lats) and all(-90 <= v <= 90 for v in lats)
assert all(p.find("g:time", ns).text.endswith("Z") and p.find("g:ele", ns) is not None for p in points)
# One point to a line, so a file cut short loses at most its last line and the closing one.
lines = text.splitlines()
assert sum(line.startswith("<trkpt ") and line.endswith("</trkpt>") for line in lines) == 24
assert lines[-1] == "</trkseg></trk></gpx>"
ET.fromstring("\n".join(lines[:10]) + "\n</trkseg></trk></gpx>\n")
# Tracks cut by power loss and closed by closeCut(): each parses, with every whole point kept.
for name, kept in (("line", 24), ("mid", 24), ("header", 0), ("footer", 24), ("whole", 24)):
    cut = ET.parse(root / f"build/gpx-cut-{name}.gpx").getroot()
    assert len(cut.findall("g:trk/g:trkseg/g:trkpt", ns)) == kept, name
print("gpx track: 24 points, well formed, and a cut file closes with one line; cut tracks closed in place parse")
