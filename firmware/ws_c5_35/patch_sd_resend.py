# Builds this project's copy of the framework's SD library with two corrections to
# sd_diskio.cpp, and a count of what the card answers to each block written.
#
# The card answers every block with a data response; masked with 0x1F it is 0x05 accepted,
# 0x0B rejected for a bad checksum, 0x0D rejected as a write error. The framework compares
# against 0x0A and 0x0C, which never occur, so a block the card rejects for its checksum is
# never sent again: in a run of blocks the whole write fails (the short write with error 5
# seen on rides), and a single block is taken as written. With LOOKOUT_SD_RESEND (the
# default) a rejected block is sent again; with LOOKOUT_SD_RESEND=0 the framework's own
# behaviour is kept and only counted, for a bench's comparison.
#
# The copy goes to lib/SD, which the build prefers to the framework's library and which git
# ignores; it is made again on every build from the framework's own files, so this project
# carries no second copy. The build stops if the framework's code is not as expected.
Import("env")
import os
import shutil

def build(env):
    framework = env.PioPlatform().get_package_dir("framework-arduinoespressif32")
    source = os.path.join(framework, "libraries", "SD")
    target = os.path.join(env.subst("$PROJECT_DIR"), "lib", "SD")
    if not os.path.isfile(os.path.join(source, "src", "sd_diskio.cpp")):
        raise Exception("patch_sd_resend: no SD library in the framework at %s" % source)
    if os.path.isdir(target):
        shutil.rmtree(target)
    shutil.copytree(source, target)
    path = os.path.join(target, "src", "sd_diskio.cpp")
    text = open(path).read()
    edits = [
        # Count every data response, accepted or not.
        ("  return (card->spi->transfer(0xFF) & 0x1F);\n}\n",
         "  const char response = (card->spi->transfer(0xFF) & 0x1F);\n"
         "  if (lookout_sd_data_response) lookout_sd_data_response(response);\n"
         "  return response;\n}\n"),
        ("char sdWriteBytes(uint8_t pdrv, const char *buffer, char token) {\n",
         "extern \"C\" void lookout_sd_data_response(char response) __attribute__((weak));\n"
         "#ifndef LOOKOUT_SD_RESEND\n#define LOOKOUT_SD_RESEND 1\n#endif\n"
         "#define LOOKOUT_SD_CRC_REJECTED (LOOKOUT_SD_RESEND ? 0x0B : 0x0A)\n"
         "#define LOOKOUT_SD_WRITE_ERROR (LOOKOUT_SD_RESEND ? 0x0D : 0x0C)\n"
         "char sdWriteBytes(uint8_t pdrv, const char *buffer, char token) {\n"),
        # One block: a checksum rejection is sent again; any other refusal is a failure.
        ("      if (token == 0x0A) {\n        continue;\n      } else if (token == 0x0C) {\n        return false;\n      }\n",
         "      if (token == LOOKOUT_SD_CRC_REJECTED) {\n        continue;\n      } else if (token == LOOKOUT_SD_WRITE_ERROR) {\n        return false;\n"
         "      } else if (LOOKOUT_SD_RESEND && token != 0x05) {\n        return false;\n      }\n"),
        # A run of blocks: after a checksum rejection, carry on from the blocks the card says it took.
        ("        if (token == 0x0A) {\n          sdDeselectCard(pdrv);\n",
         "        if (token == LOOKOUT_SD_CRC_REJECTED) {\n          sdDeselectCard(pdrv);\n"),
    ]
    # Where a write gives up, each place counted (lookout_sd_write_step): a bench names the step.
    edits += [
        ("  if (!sdWait(pdrv, 500)) {\n    return 0;\n  }\n\n  card->spi->write(token);",
         "  if (!sdWait(pdrv, 500)) {\n    if (lookout_sd_write_step) lookout_sd_write_step(1);\n    return 0;\n  }\n\n  card->spi->write(token);"),
        ("      if (sdTransaction(pdrv, SET_WR_BLK_ERASE_COUNT, currentCount, NULL)) {\n        return false;\n      }",
         "      if (sdTransaction(pdrv, SET_WR_BLK_ERASE_COUNT, currentCount, NULL)) {\n        if (lookout_sd_write_step) lookout_sd_write_step(2);\n        return false;\n      }"),
        ("      if (!sdWait(pdrv, 500)) {\n        break;\n      }\n\n      if (currentCount == 0) {",
         "      if (!sdWait(pdrv, 500)) {\n        if (lookout_sd_write_step) lookout_sd_write_step(3);\n        break;\n      }\n\n      if (currentCount == 0) {"),
        # After a run of blocks the card is asked how it is. A garbled answer is not a failed
        # write: the card is asked again, up to three times, and only a clean error fails it.
        ("        unsigned int resp;\n        if (sdTransaction(pdrv, SEND_STATUS, 0, &resp) || resp) {\n          return false;\n        }\n        return true;\n      } else {",
         "        unsigned int resp = 0;char said = 0;\n"
         "        for (int ask = 0; ask < (LOOKOUT_SD_RESEND ? 3 : 1); ++ask) {\n"
         "          resp = 0;said = sdTransaction(pdrv, SEND_STATUS, 0, &resp);\n"
         "          if (lookout_sd_status) lookout_sd_status(said, resp);\n"
         "          if (!said && !resp) break;\n"
         "        }\n"
         "        if (said || resp) {\n          if (lookout_sd_write_step) lookout_sd_write_step(4);\n          return false;\n        }\n        return true;\n      } else {"),
        ("        if (sdCommand(pdrv, STOP_TRANSMISSION, 0, NULL)) {\n          break;\n        }",
         "        if (sdCommand(pdrv, STOP_TRANSMISSION, 0, NULL)) {\n          if (lookout_sd_write_step) lookout_sd_write_step(5);\n          break;\n        }"),
        ("        } else {\n          break;\n        }\n      }\n    } else {\n      break;\n    }\n  }\n  sdDeselectCard(pdrv);\n  return false;\n}\n\nunsigned long sdGetSectorsCount",
         "        } else {\n          if (lookout_sd_write_step) lookout_sd_write_step(7);\n          break;\n        }\n      }\n    } else {\n      if (lookout_sd_write_step) lookout_sd_write_step(6);\n      break;\n    }\n  }\n  sdDeselectCard(pdrv);\n  return false;\n}\n\nunsigned long sdGetSectorsCount"),
        ("extern \"C\" void lookout_sd_data_response(char response) __attribute__((weak));\n",
         "extern \"C\" void lookout_sd_data_response(char response) __attribute__((weak));\n"
         "extern \"C\" void lookout_sd_write_step(int where) __attribute__((weak));\n"
         "extern \"C\" void lookout_sd_status(char said, unsigned int resp) __attribute__((weak));\n"),
    ]
    for old, new in edits:
        if text.count(old) != 1:
            raise Exception("patch_sd_resend: the framework's sd_diskio.cpp is not as expected near: %r" % old[:60])
        text = text.replace(old, new)
    # The file is Espressif's, under the Apache licence, which asks that a changed file says it was changed.
    text = ("// Changed for Lookout from the file in the Arduino core for ESP32 (libraries/SD/src/sd_diskio.cpp): a block\n"
            "// the card rejects for its checksum is sent again, the card's status after a run of blocks is asked up to\n"
            "// three times, and what the card answers is counted. Every change is a line that names LOOKOUT_ or\n"
            "// lookout_; the script that makes them is patch_sd_resend.py.\n" + text)
    open(path, "w").write(text)
    print("patch_sd_resend: lib/SD from framework %s, resend %s" % (
        env.PioPlatform().get_package_version("framework-arduinoespressif32"),
        "off" if "-DLOOKOUT_SD_RESEND=0" in " ".join(env.get("BUILD_FLAGS", [])) else "on"))

build(env)
