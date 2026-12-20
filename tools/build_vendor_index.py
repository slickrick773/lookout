"""Build the optional Lookout SD vendor index from a Wireshark manuf export."""
import argparse
import os
from pathlib import Path
import struct
import tempfile


def build(lines):
    entries = {}
    for number, line in enumerate(lines, 1):
        line = line.partition("#")[0].strip()
        if not line:
            continue
        parts = line.split(None, 2)
        address, _, width = parts[0].partition("/")
        bits = int(width or 24)
        if bits not in (24, 28, 36):
            continue
        octets = bytes.fromhex(address.replace(":", ""))
        if len(parts) < 2 or not (bits <= len(octets)*8 <= 48):
            raise ValueError(f"Invalid manufacturer record on line {number}")
        prefix = int.from_bytes(octets.ljust(6, b"\0"), "big") >> (48-bits)
        key = bytes([bits]) + (prefix << (40-bits)).to_bytes(5, "big")
        name = parts[1].encode("utf-8")
        if len(name) >= 40 or b"\0" in name:
            raise ValueError(f"Invalid short vendor name on line {number}")
        if entries.setdefault(key, name) != name:
            raise ValueError(f"Conflicting assignments on line {number}")
    if not entries:
        raise ValueError("No supported manufacturer prefixes")
    return b"LOV1" + struct.pack("<I", len(entries)) + b"".join(
        key + entries[key].ljust(40, b"\0") for key in sorted(entries))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manuf", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    with args.manuf.open(encoding="utf-8") as source:
        index = build(source)
    with tempfile.NamedTemporaryFile(dir=args.output.parent, delete=False) as tmp:
        try:
            tmp.write(index)
            tmp.close()
            os.replace(tmp.name, args.output)
        finally:
            Path(tmp.name).unlink(missing_ok=True)
    print(f"{(len(index)-8)//46} prefixes written")
