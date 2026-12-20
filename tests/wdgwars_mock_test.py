"""WDG Wars' upload address, played by this computer for itself: 127.0.0.1 only, nothing leaves it.

build/wdgwars-mock-test sends made-up recordings with the request the board builds
(src/upload_plan.h). The server here takes the body apart and answers as the test asks: what
arrived must be the recording byte for byte, and each answer must be read as docs/UPLOADS.md says.
What the real service answers is not known from this; the answers are made up from the public
pages (docs/WDGWARS-PLAN.md).
"""
import email
import http.server
import json
import subprocess
import tempfile
import threading
from pathlib import Path

root = Path(__file__).resolve().parents[1]
program = root / "build/wdgwars-mock-test"
KEY = "made-up-key-" + "0123456789abcdef" * 3 + "wxyz"       # 64 characters, as the service's keys are.
HEADER = (b"WigleWifi-1.6,appRelease=lookout,model=ws-c5-35\n"
          b"MAC,SSID,AuthMode,FirstSeen,Channel,Frequency,RSSI,CurrentLatitude,CurrentLongitude,"
          b"AltitudeMeters,AccuracyMeters,RCOIs,MfgrId,Type\n")


def row(i, name):
    kind = b"BLE" if i % 5 == 4 else b"WIFI"
    return (b"02:00:00:%02x:%02x:%02x," % (i >> 16 & 255, i >> 8 & 255, i & 255) + name +
            b",[WPA2-PSK-CCMP][ESS],2026-01-02 03:04:05,6,2437,-60,0.100000,0.200000,5,3.0,,," + kind + b"\n")


# Names that could upset a careless reader: dashes as a boundary has, bytes that are not text, none.
NAMES = [b"desk net", b"--lookout-upload-boundary", b"caf\xc3\xa9 \xff\xfe", b"", b"a;b=\"c\"", b"cr\rin it"]
small = HEADER + b"".join(row(i, NAMES[i % len(NAMES)]) for i in range(60))
large = HEADER + b"".join(row(i, NAMES[i % len(NAMES)]) for i in range(30000))


class Mock(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    reply = (200, {}, b"")
    drop = None                 # "answer": the whole body is read, then nothing. "body": gone part way.
    seen = []

    def do_POST(self):
        length = int(self.headers["Content-Length"])
        if Mock.drop == "body":
            self.rfile.read(1000)
            self.close_connection = True
            return
        body = self.rfile.read(length)
        self.connection.settimeout(0.2)
        try:
            beyond = self.rfile.read(1)     # Nothing may follow what Content-Length counted.
        except TimeoutError:
            beyond = b""
        Mock.seen.append((self.path, self.headers, length, body, beyond))
        self.close_connection = True
        if Mock.drop == "answer":
            return
        status, extra, text = Mock.reply
        self.send_response(status)
        for name, value in extra.items():
            self.send_header(name, value)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(text)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(text)

    def log_message(self, *args):
        pass


def file_part(headers, body):
    """The one part of the body: by hand from the boundary, and by the standard library's reader."""
    message = email.message_from_bytes(b"Content-Type: " + headers["Content-Type"].encode() + b"\r\n\r\n" + body)
    assert message.is_multipart() and len(message.get_payload()) == 1 and not message.defects
    part = message.get_payload()[0]
    assert part.get_param("name", header="content-disposition") == "file"
    assert part.get_filename() == "lookout_wardrive_007.csv" and part.get_content_type() == "text/csv"
    edge = b"--" + message.get_boundary().encode()
    assert body.startswith(edge + b"\r\n") and body.endswith(b"\r\n" + edge + b"--\r\n")
    by_hand = body[body.index(b"\r\n\r\n") + 4:-len(b"\r\n" + edge + b"--\r\n")]
    assert part.get_payload(decode=True) == by_hand
    return by_hand


server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Mock)
threading.Thread(target=server.serve_forever, daemon=True).start()
with tempfile.TemporaryDirectory() as folder:
    keys, recording = Path(folder, "keys"), Path(folder, "recording.csv")
    keys.write_text("# made up\nwifi_name=Desk Net\nwdgwars_key=%s\n" % KEY)

    def send(data, status=200, text=b"", extra=None, drop=None):
        recording.write_bytes(data)
        Mock.reply, Mock.drop = (status, extra or {}, text), drop
        Mock.seen.clear()
        ran = subprocess.run([program, str(server.server_port), keys, recording], capture_output=True, timeout=60)
        assert ran.returncode == 0, (ran.returncode, ran.stderr)
        assert KEY.encode() not in ran.stdout + ran.stderr and not ran.stderr
        return ran.stdout.decode()

    GOOD = json.dumps({"ok": True, "imported": 48, "merged_samples": 12}).encode()
    # What arrives is the recording, byte for byte; a last row cut short by power-off is left out.
    for data, kept in ((small, small), (large, large), (small + b"02:00:00:ff:ff:ff,half a ro", small)):
        said = send(data, text=GOOD)
        assert said == "http=200 verdict=sent bytes=%d mark=wdgwars %d 1/1 sent\n" % (len(kept), len(data)), said
        (path, headers, length, body, beyond), = Mock.seen
        assert path == "/api/upload-csv" and headers["Host"] == "wdgwars.pl" and headers.get_all("X-API-Key") == [KEY]
        assert "Content-Encoding" not in headers and "Transfer-Encoding" not in headers
        assert len(body) == length and beyond == b""
        assert file_part(headers, body) == kept
        assert KEY.encode() not in body

    # What each answer is taken to mean.
    for status, text, extra, want in (
            (200, b'{"imported": 48, "merged_samples": 12}', {}, "later"),      # Nothing says it went well.
            (200, b'{"ok": false, "error": "made up"}', {}, "later"),
            (200, b"<html>made up</html>", {}, "later"),
            (202, b'{"ok": true, "job_id": 7}', {}, "sent"),                    # Taken in, waiting its turn.
            (401, b'"Invalid API key"', {}, "stop"),
            (413, b"{}", {}, "refused"),
            (429, b"{}", {"Retry-After": "3600"}, "stop"),
            (500, b"", {}, "later"),
            (503, b"", {}, "again")):
        said = send(small, status, text, extra)
        mark = {"refused": "wdgwars %d 1/1 refused %d" % (len(small), status),
                "sent": "wdgwars %d 1/1 sent" % len(small)}.get(want, "none")
        assert said == "http=%d verdict=%s bytes=%d mark=%s\n" % (status, want, len(small), mark), said
        assert len(Mock.seen) == 1
    # The connection dropped, after the whole body and part way through it.
    for drop, data in (("answer", small), ("body", large)):
        said = send(data, drop=drop)
        assert said == "http=0 verdict=again bytes=%d mark=none\n" % len(data), said
server.shutdown()
print("wdgwars mock: the file part is the recording byte for byte (%d and %d bytes, and one cut short); "
      "200, 202, 401, 413, 429, 500, 503 and two dropped connections read as meant" % (len(small), len(large)))
