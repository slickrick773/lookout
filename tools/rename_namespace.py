#!/usr/bin/env python3
"""One-off, kept for the record: the pages came from Skateboard's examples
folder, where they lived in the namespace `example`. This renamed them to
`lookout` and gave the firmware's own build flags the LOOKOUT_ prefix. Flags
that Skateboard's headers read (SKATEBOARD_PLATFORM_*, SKATEBOARD_BSP_*,
SKATEBOARD_ORIENTATION) keep their names.
"""
import glob
import re

FIRMWARE = "firmware/ws_c5_35/src/main.cpp"


def main():
    files = glob.glob("src/*.h") + glob.glob("tests/*.cpp") + glob.glob("previews/*") + [FIRMWARE]
    for path in files:
        text = open(path).read()
        text = re.sub(r"\bnamespace example\b", "namespace lookout", text)
        text = re.sub(r"\busing namespace example\b", "using namespace lookout", text)
        text = re.sub(r"\bexample::", "lookout::", text)
        open(path, "w").write(text)
    text = open(FIRMWARE).read()
    text = text.replace(
        "#if SKATEBOARD_EXAMPLE_KIT && defined(SKATEBOARD_WIFI_SCAN) && defined(SKATEBOARD_DEVICE_SCAN_BENCH)",
        "#ifdef SKATEBOARD_DEVICE_SCAN_BENCH",
    )
    text = re.sub(r"SKATEBOARD_(?!PLATFORM_|BSP_|ORIENTATION)", "LOOKOUT_", text)
    open(FIRMWARE, "w").write(text)
    print("renamed", len(files), "files")


if __name__ == "__main__":
    main()
