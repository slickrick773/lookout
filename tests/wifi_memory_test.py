#!/usr/bin/env python3
"""A network's name and password are kept in memory, never written to the flash.

The Arduino core starts the Wi-Fi driver keeping what it is told in the flash; WiFi.persistent(false) after
the first WiFi.mode() changes nothing. Lookout's upload joined its network that way, so a join cut short left
the name and password in the saved settings. This reads the source for what
keeps that from coming back: the kit's helper clears what is there and tells the driver, every start reaches
it before anything is joined, and nothing joins a network without asking whether the driver was told.
It cannot show what a board's flash holds: that is the board's WIFI,in_memory= line and a read of its settings.
"""
import os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KIT = os.path.join(ROOT, "kit", "platform", "esp32-c5")
read = lambda *path: open(os.path.join(*path), encoding="utf-8").read()
ram, scan = read(KIT, "wifi_ram.h"), read(KIT, "wifi_scan.h")
update, host = read(KIT, "node_update.h"), read(KIT, "node_update_host.h")
main, upload = read(ROOT, "firmware/ws_c5_35/src/main.cpp"), read(ROOT, "firmware/ws_c5_35/src/upload_run.h")
node = read(ROOT, "firmware/xiao_c5_node/src/main.cpp")

wrong = []
keep = ram[ram.index("inline bool wifiKeepInMemory()"):]
if not (0 < keep.find("esp_wifi_set_config(WIFI_IF_STA,&blank)") < keep.find("esp_wifi_set_storage(WIFI_STORAGE_RAM)")):
    wrong.append("what an earlier build left in the flash is not cleared before the driver is told to use memory")
if "s.inMemory=esp_wifi_set_storage(WIFI_STORAGE_RAM)==ESP_OK;" not in keep:
    wrong.append("the driver's answer to being told is not kept")
if not re.search(r"WiFi\.mode\(WIFI_STA\);WiFi\.disconnect\(\);\s*wifiKeepInMemory\(\);", scan):
    wrong.append("the scan's start does not tell the driver to keep networks in memory")
if not re.search(r"WiFi\.mode\(WIFI_STA\);\s*c5::wifiKeepInMemory\(\);", main):
    wrong.append("a start for uploads only does not tell the driver")
if not re.search(r"WiFi\.mode\(WIFI_STA\);\s*WiFi\.disconnect\(\);\s*c5::wifiKeepInMemory\(\);", node):
    wrong.append("a node's start does not tell the driver")
# Every join, and the access point: asked first, in the same function, whether the driver keeps it in memory.
for name, text, call in (("the upload", upload, "WiFi.begin("), ("a node's update", update, "WiFi.begin("), ("the update's access point", host, "WiFi.softAP(")):
    at = text.find(call)
    asked = text.rfind("wifiInMemory()", 0, at)
    if at < 0 or asked < 0 or at - asked > 900:
        wrong.append("%s hands a password to the driver without asking where it keeps it" % name)
for name, text in (("main.cpp", main), ("upload_run.h", upload), ("the node", node), ("node_update.h", update), ("node_update_host.h", host), ("wifi_scan.h", scan)):
    if "WiFi.persistent(" in text:
        wrong.append("%s still relies on WiFi.persistent(), which is too late after the first WiFi.mode()" % name)
for line in wrong:
    print("wifi memory:", line)
if wrong:
    sys.exit(1)
print("wifi memory: the driver is told at every start, what was left is cleared, and nothing joins without asking")
