#!/usr/bin/env python3
"""The handheld's count of what SEND ALL would send, taken as it is written and run at the desk.

It fails if the handheld's count() returns nothing for drives that are due, as it did from 2026-12-16 to
2026-12-25. It takes count() word for word out of firmware/ws_c5_35/src/upload_run.h, compiles it against
src/upload_plan.h with made-up stand-ins for the card, and asks it about a card that holds two recordings no
service has had. Nothing of the handheld is changed. Made-up keys.

Run: make handheld-send-all-check
"""
import pathlib, re, subprocess, sys

root = pathlib.Path(__file__).resolve().parent.parent
source = (root / "firmware/ws_c5_35/src/upload_run.h").read_text(encoding="utf-8")
start = source.index("static unsigned count(const up::Keys& keys,bool listAgain=true) {")
depth, at = 0, source.index("{", start)
for at in range(at, len(source)):
    depth += source[at] == "{"
    depth -= source[at] == "}"
    if depth == 0:
        break
count = source[start:at + 1]
line = source[:start].count("\n") + 1

harness = r'''
#include "files_app.h"
#include "upload_plan.h"
#include <cstdio>
namespace up=lookout::upload;
using View=lookout::FilesApp::Uploads;
namespace matchlog {const char recHeader[]="WigleWifi-1.6,made up\nMAC,SSID\n";}
enum class Op {List};
struct Found {uint16_t number;uint32_t size;};
static Found found[2]={{1,4000},{2,5000}};static size_t foundCount=2;
static View shared;
static int card(Op) {return 2;}
static up::Marks marksOf(unsigned,uint32_t) {return {};}          // No service has had either.
static bool named() {return false;}                                // SEND ALL: nothing named.
static bool chosen(const Found&) {return true;}
static bool takesPart(up::Service s,bool one,bool) {return up::takesPart(s,one);}
template<typename Change> static void show(Change change) {change(shared);}
''' + count + r'''
int main() {
    const char text[]="wifi_name=Desk Net\nwardrift_key=wdk_made_up_0001\n";
    up::Keys keys;up::parseKeys(text,sizeof text-1,keys);
    const unsigned due=count(keys);
    const unsigned owed=shared.service[static_cast<size_t>(up::Service::Wardrift)].due;
    std::printf("%u %u\n",due,owed);
    return 0;
}
'''
build = root / "build"
build.mkdir(exist_ok=True)
(build / "handheld_send_all_check.cpp").write_text(harness, encoding="utf-8")
subprocess.run(["c++", "-std=c++17", "-O1", "-w", f"-I{root}/kit/include", f"-I{root}/src",
                str(build / "handheld_send_all_check.cpp"), "-o", str(build / "handheld-send-all-check")], check=True)
due, owed = map(int, subprocess.run([str(build / "handheld-send-all-check")], check=True, capture_output=True, text=True).stdout.split())
print(f"firmware/ws_c5_35/src/upload_run.h:{line} count(): the page is told {owed} recordings are due; count() returns {due}")
if owed and not due:
    print("SEND ALL takes what count() returns as how many drives to send: with 0 it ends as nothing to send, the network never joined")
    sys.exit(1)
if due != 2:
    print("two recordings are due to a service that takes part in SEND ALL: 2 expected")
    sys.exit(1)
print("count() returns what is due")
