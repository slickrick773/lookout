"""The kit: Skateboard's code, copied into this repository so that it builds on its own.

  python3 tools/kit_copy.py           check kit/ against the commit in skateboard.pin
  python3 tools/kit_copy.py --copy    replace kit/ with the kit at that commit

kit/ holds the kit's include/, src/, backends/ and platform/ at that commit, unchanged. The kit is changed in
its own repository; then skateboard.pin is moved and the copy made again. Do not edit kit/ here. The check
needs a Skateboard checkout beside this repository; without one there is nothing to compare against and the
build goes on with the copy as it is. This runs before every firmware build.
"""
import filecmp
import os
import shutil
import subprocess
import sys
import tempfile

PARTS = ("include", "src", "backends", "platform")


def files(top):
    return sorted(os.path.relpath(os.path.join(d, f), top) for d, _, names in os.walk(top) for f in names)


def pinned(root, into):
    """The kit's parts at the pinned commit, unpacked into a folder; False without a checkout that has it."""
    pin = open(os.path.join(root, "skateboard.pin")).read().split()[0]
    kit = os.path.join(root, "..", "skateboard")
    packed = os.path.join(into, "kit.tar")
    try:
        subprocess.run(["git", "-C", kit, "archive", "-o", packed, pin, *PARTS], check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    except Exception:
        return False
    subprocess.run(["tar", "-x", "-f", packed, "-C", into], check=True)
    os.remove(packed)
    return True


def check(root):
    pin = open(os.path.join(root, "skateboard.pin")).read().split()[0]
    mine = os.path.join(root, "kit")
    if not all(os.path.isdir(os.path.join(mine, part)) for part in PARTS):
        sys.exit("kit: kit/ is missing or not whole")
    with tempfile.TemporaryDirectory() as there:
        if not pinned(root, there):
            print("kit: the copy of %s (no Skateboard checkout beside this one to compare with)" % pin[:12])
            return
        want, have = files(there), [f for f in files(mine) if f != "README.md"]
        wrong = sorted(set(want) ^ set(have)) + [f for f in want if f in have and not filecmp.cmp(
            os.path.join(there, f), os.path.join(mine, f), shallow=False)]
        if wrong:
            sys.exit("kit: kit/ is not the kit at %s: %s%s\nCopy it again (--copy), or move skateboard.pin on purpose."
                     % (pin[:12], ", ".join(wrong[:5]), " and %d more" % (len(wrong) - 5) if len(wrong) > 5 else ""))
    print("kit: the copy of %s, unchanged" % pin[:12])


def copy(root):
    mine = os.path.join(root, "kit")
    with tempfile.TemporaryDirectory() as there:
        if not pinned(root, there):
            sys.exit("kit: no Skateboard checkout beside this repository has the commit in skateboard.pin")
        for part in PARTS:
            shutil.rmtree(os.path.join(mine, part), ignore_errors=True)
            shutil.copytree(os.path.join(there, part), os.path.join(mine, part))
    check(root)


try:
    Import("env")  # Under PlatformIO.
    check(os.path.join(env.subst("$PROJECT_DIR"), "..", ".."))
except NameError:
    if __name__ == "__main__":
        HERE = os.path.dirname(os.path.abspath(__file__))
        (copy if sys.argv[1:] == ["--copy"] else check)(os.path.normpath(os.path.join(HERE, "..")))
