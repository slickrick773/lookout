"""The zip WiGLE is sent, opened by another reader: the recording must come back byte for byte.

Nothing leaves this computer. Python's zlib packs the rows here; on the board the compressor in the
chip's ROM does, so this proves the request and the zip round it, not that compressor.
"""
import email
import io
import subprocess
import tempfile
import zipfile
import zlib
from pathlib import Path

program = Path(__file__).resolve().parents[1] / "build/wigle-zip-test"
HEADER = (b"WigleWifi-1.6,appRelease=lookout,model=ws-c5-35\n"
          b"MAC,SSID,AuthMode,FirstSeen,Channel,Frequency,RSSI,CurrentLatitude,CurrentLongitude,"
          b"AltitudeMeters,AccuracyMeters,RCOIs,MfgrId,Type\n")


def row(i):
    return (b"02:00:00:%02x:%02x:%02x,desk %d,[WPA2-PSK-CCMP][ESS],2026-01-02 03:%02d:%02d,%d,2437,-%d,0.%06d,0.%06d,5,3.0,,,WIFI\n"
            % (i * 7 >> 16 & 255, i * 7 >> 8 & 255, i * 7 & 255, i * 31 % 977, i // 60 % 60, i % 60, i % 11 + 1, 40 + i % 50, i * 13, i * 17))


for name, rows in (("lookout_wardrive_012.csv", 1), ("lookout_wardrive_99999.csv", 30000), ("lookout_wardrive_999_part32.csv", 400)):
    raw = HEADER + b"".join(map(row, range(rows)))
    squeeze = zlib.compressobj(1, zlib.DEFLATED, -15)
    packed = squeeze.compress(raw) + squeeze.flush()
    with tempfile.TemporaryDirectory() as folder:
        paths = [Path(folder) / n for n in ("raw", "packed", "request")]
        paths[0].write_bytes(raw)
        paths[1].write_bytes(packed)
        subprocess.run([program, name, *paths], check=True)
        head, body = paths[2].read_bytes().split(b"\r\n\r\n", 1)
    line, headers = head.split(b"\r\n", 1)
    assert line == b"POST /api/v2/file/upload HTTP/1.1"
    fields = email.message_from_bytes(headers)
    assert int(fields["Content-Length"]) == len(body)
    form = email.message_from_bytes(b"Content-Type: " + fields["Content-Type"].encode() + b"\r\n\r\n" + body)
    part, = form.get_payload()
    assert part.get_filename() == name[:-4] + ".zip" and part.get_content_type() == "application/zip"
    start = body.index(b"\r\n\r\n") + 4
    archive = body[start:body.rindex(b"\r\n--")]
    with zipfile.ZipFile(io.BytesIO(archive)) as z:
        assert z.testzip() is None and z.namelist() == [name] and z.read(name) == raw
print("wigle zip: the recording comes back whole from the request")
