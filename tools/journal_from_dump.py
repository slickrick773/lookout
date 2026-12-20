#!/usr/bin/env python3
"""Turn a serial capture of the firmware's dump mode into the journal's files.

usage: journal_from_dump.py CAPTURE OUTPUT_DIRECTORY

The dump build (-DLOOKOUT_DEVICE_LOG_DUMP) prints each journal file on the card
as lines `JDUMP,<file>,L,<record>` for a whole line and `JDUMP,<file>,P,<text>`
for a last line with no end. This writes them back out as files, byte for
byte, and prints the names in order for the reader.
"""
import os
import re
import sys


def main(capture, directory):
    os.makedirs(directory, exist_ok=True)
    files = {}
    for line in open(capture, errors="replace"):
        found = re.search(r"JDUMP,(\d{3}),([LP]),(.*)$", line.rstrip("\r\n"))
        if not found:
            continue
        number, kind, text = found.groups()
        files.setdefault(number, []).append(text + ("\n" if kind == "L" else ""))
    names = []
    for number in sorted(files):
        name = os.path.join(directory, "lookout_journal_%s.txt" % number)
        with open(name, "w", newline="") as out:
            out.write("".join(files[number]))
        names.append(name)
    print(" ".join(names))


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2])
