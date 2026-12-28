"""PlatformIO pre-script: what SPECTRUM's raw capture (src/iq_capture.cpp) needs from the link.

Two of Espressif's libraries that the Arduino core does not carry (radio/, Apache-2.0), the place
the radio writes its samples, and two checks: that the three libraries the capture's calls were
written for are those very files, and that the program's own fixed memory ends below the place
the samples land.
"""
import hashlib
import os
import subprocess

Import("env")  # noqa: F821  (PlatformIO supplies it)
BUFFER = 0x40830000
KNOWN = {
    "libphy.a": "dbf33c418c8d408d4005c849d12a1432deea82e2e5e57de3c8ddf914d104fffb",
    "librftest.a": "0f9680b41612762d854accf2334412e3e01b206a3ec290bbbb232842fdaec7ba",
    "libbttestmode.a": "a69f6ece10de8d639937be7d64e419f3f6bf0f4bcd0569996f7a63aa643a6c1b",
}
radio = os.path.join(env.subst("$PROJECT_DIR"), "radio")  # noqa: F821
if not os.path.isdir(radio):  # A node borrows the handheld's copies.
    radio = os.path.join(env.subst("$PROJECT_DIR"), "..", "ws_c5_35", "radio")  # noqa: F821
framework = os.path.join(env.PioPlatform().get_package_dir("framework-arduinoespressif32-libs"), "esp32c5", "ld")  # noqa: F821

for name, wanted in KNOWN.items():
    path = os.path.join(framework if name == "libphy.a" else radio, name)
    with open(path, "rb") as library:
        if hashlib.sha256(library.read()).hexdigest() != wanted:
            raise Exception("spectrum: %s is not the version the capture was written for. The calls in "
                            "src/iq_capture.cpp must be checked against it first." % name)

env.Append(LIBPATH=[radio], LIBS=["rftest", "bttestmode", "phy"], LINKFLAGS=["-Wl,--defsym=lookout_iq_bank=0x%x" % BUFFER])  # noqa: F821


def check(source, target, env):
    nm = env.subst("$CC").replace("-gcc", "-nm")
    for line in subprocess.check_output([nm, str(target[0])], text=True, env=dict(os.environ, PATH=env["ENV"]["PATH"])).splitlines():
        if line.endswith(" _bss_end") and int(line.split()[0], 16) > BUFFER:
            raise Exception("spectrum: the program's own memory reaches the place the samples land")


env.AddPostAction("$BUILD_DIR/${PROGNAME}.elf", check)  # noqa: F821
