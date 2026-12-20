"""PlatformIO pre-script: tell the firmware which commit it was built from.

Defines LOOKOUT_BUILD as the version in VERSION.txt (not VERSION: on a disk that ignores case that name hides the C++ header <version>), a hyphen and the short commit, with a plus
sign when the working tree had changes that were not committed: 0.1.0-29ED89B. Shown on the
settings page as VERSION.
"""
import os
import subprocess

Import("env")  # noqa: F821  (PlatformIO supplies it)
root = os.path.join(env.subst("$PROJECT_DIR"), "..", "..")  # noqa: F821
# Framework diagnostics can embed __FILE__ in the shipped image. Keep source
# names useful without including the builder's home or workspace location.
for directory, label in ((os.path.expanduser("~"), "build-home"),
                         (env.subst("$PROJECT_PACKAGES_DIR"), "packages"),
                         (os.path.realpath(os.path.join(root, "..")), "workspace")):
    directory = os.path.realpath(directory)
    if directory != os.path.sep:
        env.Append(CCFLAGS=["-ffile-prefix-map=" + directory + "=" + label])
try:
    commit = subprocess.check_output(["git", "-C", root, "rev-parse", "--short=7", "HEAD"], text=True).strip()
    dirty = subprocess.check_output(["git", "-C", root, "status", "--porcelain", "--untracked-files=no"], text=True).strip()
    version = commit.upper() + ("+" if dirty else "")
    with open(os.path.join(root, "VERSION.txt")) as number:
        version = number.read().strip() + "-" + version
except Exception:
    version = "UNKNOWN"
env.Append(CPPDEFINES=[("LOOKOUT_BUILD", '\\"%s\\"' % version)])  # noqa: F821
print("lookout build: %s" % version)
