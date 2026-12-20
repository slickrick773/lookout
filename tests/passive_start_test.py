#!/usr/bin/env python3
"""PASSIVE SCAN holds from the first pass, not from the first turn of loop().

The scans start in setup(), during the splash. Begun as the build has them (asking), a board set to listen sent
probe and scan requests for its first two seconds. This reads the firmware's
source for the three things that keep that from coming back: each scan is begun as the saved setting has it,
the settings are loaded before either is begun, and a node is told to ask only once the setting has been read.
"""
import os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
main = open(os.path.join(ROOT, "firmware/ws_c5_35/src/main.cpp"), encoding="utf-8").read()
node = open(os.path.join(ROOT, "firmware/xiao_c5_node/src/main.cpp"), encoding="utf-8").read()

def body(source, opening):
    start = source.index(opening)
    return source[start:source.index("\n}\n", start)]

wrong = []
if "config.active=asksAtStart(LOOKOUT_WIFI_SCAN_ACTIVE)" not in body(main, "static bool beginWifiScan() {"):
    wrong.append("the Wi-Fi scan is not begun as PASSIVE SCAN has it")
if "config.active=asksAtStart(LOOKOUT_BLE_SCAN_ACTIVE)" not in body(main, "static bool startBleScan() {"):
    wrong.append("the Bluetooth scan is not begun as PASSIVE SCAN has it")
if not re.search(r"static bool asksAtStart\(bool built\) \{return built && !theScreen\(\)\.settings\(\)\.listenOnly\(\);\}", main):
    wrong.append("asksAtStart no longer reads PASSIVE SCAN")
setup = main[main.index("void setup()"):]
order = [setup.find(word) for word in ("keep::load();", "beginWifiScan()", "startBleScan()")]
if min(order) < 0 or not order[0] < order[1] < order[2]:
    wrong.append("the settings are not loaded before the scans are begun in setup()")
if not re.search(r"std::atomic<bool> on\{false\};static std::atomic<bool> active\{false\};", main):
    wrong.append("the handheld would tell its nodes to ask before the setting is read")
# A change of PASSIVE SCAN while the scans run: each scan reads it before it next
# starts listening, not once a pass, and says what it last started with.
kit = os.path.join(ROOT, "kit", "platform", "esp32-c5")
wifi = open(os.path.join(kit, "wifi_scan.h"), encoding="utf-8").read()
ble = open(os.path.join(kit, "ble_scan.h"), encoding="utf-8").read()
channels = wifi[wifi.index("for(size_t step=0;"):]
asked = channels.find("const uint32_t told=s.want.load(")
if asked < 0 or not asked < channels.find("esp_wifi_scan_start(&config,true)") or "config.scan_type=asks?" not in channels:
    wrong.append("the Wi-Fi scan no longer reads PASSIVE SCAN before each channel")
if wifi.count("s.config.active") or "static bool asksNow()" not in wifi:
    wrong.append("the Wi-Fi scan takes whether to ask from a field another task writes, or no longer says what it started with")
# "Taken up" is said of a numbered telling, and only once the driver has taken a scan told that way.
start = channels.find("esp_wifi_scan_start(&config,true)")
if "static bool takenUp(uint32_t number)" not in wifi or channels.find("if(scannedOk)s.took.store(told", start) < 0 or channels.count("s.took.store(") != 1:
    wrong.append("the Wi-Fi scan says a change is taken up before its driver has taken a scan told that way")
if ble.count("took(s,how);") != 2 or "s.tookNumber.store(s.heldNumber" not in body(ble, "static void took(State& s,const ble_gap_disc_params& how) {") \
        or "static bool takenUp(uint32_t number)" not in ble or "s.heldNumber=s.nextNumber;" not in ble:
    wrong.append("the Bluetooth scan says a change is taken up before its host has taken a start told that way")
if "Told another way since this pass was made ready" not in ble or "ble_gap_disc_cancel();break;" in ble or "s.stopsRefused.fetch_add(" not in body(ble, "static void endPass(State& s) {"):
    wrong.append("the Bluetooth scan starts a pass the old way after being told another, or lets a refused stop go by")
if ble.count("s.changed.load(std::memory_order_acquire)") < 3 or "ble_gap_disc_cancel" not in ble:
    wrong.append("the Bluetooth scan no longer ends its pass to take a change")
if "portENTER_CRITICAL(&s.nextLock);s.next=config;" not in ble or "portENTER_CRITICAL(&s.nextLock);s.config=s.next;" not in ble:
    wrong.append("the Bluetooth scan's new settings are handed over without their lock")
radio = body(main, "static void radio() {")
if "c5::WifiScan::takenUp(wifiTold)" not in radio or "c5::BleScan::takenUp(bleTold)" not in radio or "wifiTold=c5::WifiScan::active(wifiAsks);" not in radio \
        or "bleTold=c5::BleScan::configure(config);" not in radio or "RADIO,taken_up=0" not in radio:
    wrong.append("the handheld no longer checks that both scans took a change of PASSIVE SCAN")
# The Bluetooth scan's own start: it gives up its buffers and says so, and the handheld starts it again.
if "Health::NoMemory" not in ble or "vTaskDelete(nullptr)" not in ble:
    wrong.append("the Bluetooth scan waits for ever for memory it did not get")
if "health==c5::BleScan::Health::NoMemory || health==c5::BleScan::Health::NoHost" not in main or "if(!startBleScan())" not in main:
    wrong.append("the handheld does not act on a Bluetooth scan that failed to start")
# The host's own start is bounded too, one start makes one task, and a node watches the scan it started.
host = open(os.path.join(kit, "ble_host.h"), encoding="utf-8").read()
if "millis()-from>=20000" not in host or "if(!beginBleHost(s.hostHook))noHost(s);" not in ble or "compare_exchange_weak(now,Health::Starting" not in ble:
    wrong.append("the Bluetooth scan waits for ever for a host that is not coming, or two starts can both make a task")
role = body(node, "static bool set(bool on,bool active) {")
if "static void watch() {" not in node or "    blue::watch();\n" not in node or not role.find("if(table && queue && sending && seen && lock) {") < role.find("made=true;"):
    wrong.append("a node takes a Bluetooth scan's task for a running scan, or gives up for good after one failed try")
plan = body(node, "static void defaultPlan() {")
if "plan.active=false;" not in plan:
    wrong.append("a node asks before a handheld has told it whether to")
quiet = body(node, "static void listenOnly() {")
if "plan.active=false;" not in quiet or "blue::set(true,false)" not in quiet:
    wrong.append("listenOnly() no longer stops both of a node's scans asking")
lost = node[node.index("if(silentVisits>=15 || unanswered>=15) {"):]
lost = lost[:lost.index("\n        }")]
if "NODE,handheld_lost" not in lost or "listenOnly();" not in lost or "haveHandheld=false" not in lost:
    wrong.append("a node that loses its handheld goes on asking")
# A powered handheld's radio acknowledges a hello with its node link off: only the handheld's own answer counts.
taken = node[node.index("if(askedNew) {"):]
visit = body(node, "static void report() {")
# Leave to ask runs out whether or not the radio has the handheld as a peer, and "listen only" is taken before
# anything else in what a handheld asks.
if not visit.find("if(unanswered<255)++unanswered;") < visit.find("if(haveHandheld) {") or "} else if(plan.active && unanswered>=15) {" not in visit:
    wrong.append("a node with no handheld on the books keeps its leave to ask for ever")
if taken.find("if(!next.active)listenOnly();") < 0 or not taken.find("if(!next.active)listenOnly();") < taken.find("blue::set(next.bluetooth,next.active)"):
    wrong.append("a node told to listen only can go on asking when its Bluetooth role will not change")
if "if(unanswered<255)++unanswered;" not in body(node, "static void report() {") or taken.find("unanswered=0;") < 0 or not taken.find("unanswered=0;") < taken.find("if(same)return;"):
    wrong.append("a node no longer counts the visits its handheld did not answer")
for line in wrong:
    print("passive start:", line)
if wrong:
    sys.exit(1)
print("passive start: both scans begin as PASSIVE SCAN has them, after the settings are loaded; a node listens until told, and again once its handheld is lost")
