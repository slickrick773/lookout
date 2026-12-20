from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as tmp:
    source = Path(tmp) / "manuf"
    output = Path(tmp) / "vendors.bin"
    source.write_text("# synthetic nested assignments\n"
                      "04:00:00:AB:C0/36\tNarrow\tExample Narrow\n"
                      "04:00:00\tBroad\tExample Broad\n"
                      "04:00:00:A0/28\tMiddle\tExample Middle\n")
    cmd = [sys.executable, root / "tools/build_vendor_index.py", source, output]
    subprocess.run(cmd, check=True)
    subprocess.run([root / "build/vendor-index-test", output], check=True)
    good = output.read_bytes()
    with source.open("a") as file:
        file.write("04:00:00\tConflict\n")
    assert subprocess.run(cmd, stderr=subprocess.PIPE).returncode != 0
    assert output.read_bytes() == good
