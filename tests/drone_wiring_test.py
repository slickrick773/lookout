"""Check that what a drone says of itself is taken from a radio, handed on by both node programs and taken by both
boards, read from their source: a desk test cannot link those without the boards' SDKs. What is decided is
src/drone_relay.h and src/drone_facts.h, tested at the desk (tests/drone_relay_test.cpp). A program that is not in
this copy of the repository is passed by."""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]


def source(path):
    file = root / path
    return file.read_text() if file.exists() else None


def between(text, begins, ends):
    assert text.count(begins) == 1, "expected once: " + begins
    return text.split(begins, 1)[1].split(ends, 1)[0]


def ordered(text, *parts):
    at = -1
    for part in parts:
        assert text.count(part) == 1, "expected once: " + part
        assert text.index(part) > at, "out of order: " + part
        at = text.index(part)


# What a radio reads of a drone goes where this board keeps it: the hook's own body, line by line.
def hook(text, begins, *lines):
    body = between(text, begins, "}")
    assert [line.strip() for line in re.split(r"(?<=;)", body) if line.strip()] == list(lines), "the hook does: " + body


def counts_only(text, starts):
    lines = [line for line in re.findall(r"printf\((.*?)\);", text, re.S) if '"' + starts in line]
    assert len(lines) == 1, "one line of counts: " + starts
    for given in re.findall(r"%[-0-9.]*[a-zA-Z]+", lines[0]):
        assert given in ("%d", "%u", "%lu"), "the cable gets counts only: " + given


seen = []
node = source("firmware/xiao_c5_node/src/main.cpp")
if node:
    assert int(re.search(r"#define LOOKOUT_NODE_BUILD (\d+)", node).group(1)) >= 31
    report = between(node, "static void report() {", "\n}\n")
    # After the Hello was heard and the runs told, and let go with no board before the next one is asked for.
    ordered(report, "heard=toHandheld(frame,hello,until);", "kicks::visit(until);", "drones::visit(until);", "NODE,handheld_lost", "drones::relay->clear();", "c5::NodeRadio::send(frame,hello);")
    # The hook is set before a radio can hear.
    hook(node, "    if(relay)skateboard::core::remoteIdHeard()=[](const uint8_t address[6],const uint8_t* messages,size_t size){",
         "relay->heard(address,messages,size,millis());")
    assert "static lookout::DroneRelay* relay=nullptr;" in node and "relay=new(room) lookout::DroneRelay;" in node
    ordered(between(node, "static void visit(uint32_t until) {\n    if(!relay)return;", "\n}\n"), "relay->visit(out,sizeof out,", "return toHandheld(frame,length,until);")
    ordered(between(node, "\nvoid setup() {", "\nvoid loop() {"), "drones::begin();", "c5::NodeScanListener::begin(")
    # Every advertisement a pass is for a trial, and off.
    assert "#define LOOKOUT_NODE_BLE_EVERY_REPORT 0\n" in node and node.count("config.everyReport=LOOKOUT_NODE_BLE_EVERY_REPORT;") == 2
    assert "LOOKOUT_NODE_BLE_EVERY_REPORT" not in source("firmware/xiao_c5_node/platformio.ini"), "no build of the node switches it on"
    counts_only(node, "NODE_DRONES,")
    seen.append("the C5 node")
zero = source("firmware/s31_zero_node/main/zero_node.cpp")
if zero:
    assert int(re.search(r"#define S31_NODE_BUILD (\d+)", zero).group(1)) >= 3112
    assert "if (uuid == 0xFFFA) core::remoteIdFromService(h.address, data + 2, size - 2);" in between(zero, "static void field(", "\n}\n")
    hook(zero, "    if (relay) skateboard::core::remoteIdHeard() = [](const uint8_t address[6], const uint8_t *messages, size_t size) {",
         "relay->heard(address, messages, size, ms());")
    assert "relay = new (room) lookout::DroneRelay;" in zero
    assert "drones::relay->visit(frame, sizeof frame, network, nodeId, ms(), [until](const uint8_t *out, size_t length) { return toHandheld(out, length, until); });" in zero
    ordered(between(zero, "static void visit() {", "\n}\n"), "drones::relay->clear();", "Radio::send(frame, hello);", "drones::relay->visit(frame,", "blue::classicKept; std::copy(")
    ordered(between(zero, "void app_main(void) {", "\n}\n"), "drones::begin();", "blue::begin();")
    counts_only(zero, "S31NODE,drones,")
    seen.append("the Zero node")
handheld = source("firmware/ws_c5_35/src/main.cpp")
if handheld:
    frame = between(handheld, "static void onFrame(const uint8_t* frame,size_t length,int8_t signal,const uint8_t* from) {", "\n}\n")
    taken = between(frame, "    if(header.kind==link::Drone) {                 // What a drone said, as one of its nodes heard it", "\n    }\n")
    ordered(taken, "if(slot==mostNodes)return;", "lookout::takeDrone(*seen::drones,frame,length,millis(),lookout::DroneAge::fromNode(known[slot].radio,known[slot].apartMs))")     # A node of its own, and no other.
    # What goes by how far apart that node's last two visits were: counted before the last one's time gives way to this one's.
    ordered(frame, "known[slot].apartMs=same?lookout::DroneAge::apart(known[slot].apartMs,now-known[slot].at):UINT32_MAX;", "memcpy(known[slot].id,header.node,3);known[slot].at=now;")
    # Its own radios' hearings, for its page and for the board it may be a node of, with the time of each.
    hook(handheld, "    if(drones)skateboard::core::remoteIdHeard()=[](const uint8_t address[6],const uint8_t* messages,size_t size){",
         "const uint32_t now=millis();", "drones->heard(address,messages,size,now);",
         "if(auto* relay=up.load(std::memory_order_acquire))relay->heard(address,messages,size,now);")
    # Kept for that board only while it is its node, and for as long as its own longest pass.
    ordered(between(handheld, "static void handUp(bool on) {", "\n}\n"), "made=new(room) lookout::DroneRelay(lookout::DroneRelay::handOldMs);",
            "if(!on && made)made->clear();", "up.store(on?made:nullptr,std::memory_order_release);")
    ordered(between(handheld, "static void handDrones(uint8_t* frame) {", "\n}\n"), "seen::up.load(", "if(!relay)return;", "relay->visit(frame,", "c5::NodeRadio::deliver(to,out,length,25)")
    # As a node of the 4.3" board: that board's word and no other's, before a node's frames are let go; and its own up to it.
    down = between(frame, "    if(header.kind==link::Drone && asNode.load(std::memory_order_relaxed)) {", "\n    }\n")
    ordered(down, "its=from && !memcmp(from,manager,6)", "if(its && seen::drones)", "lookout::takeDrone(*seen::drones,frame,length,millis(),lookout::DroneFrom::Board)")   # As that board's: not in place of what it just heard itself.
    ordered(frame, "    if(header.kind==link::Drone && asNode", "    if(asNode.load(std::memory_order_relaxed)) {    // A node itself")
    ordered(between(handheld, "static void handOver(const lookout::NetworkTracker::Sighting* heard,size_t kept) {", "\n}\n"),
            "!dronesWaiting()", "c5::NodeRadio::channel(link::reportChannel)", "handAlerts(frame);", "handDrones(frame);")
    assert "if(is!=was)seen::handUp(is);" in handheld
    counts_only(handheld, "NODES,drones,frames=")
    counts_only(handheld, "NODES,drones_up,")
    seen.append("the handheld")
board = source("firmware/s31_43c_manager/main/manager.cpp")
if board:
    run = source("firmware/s31_43c_manager/main/manager_drone_run.h")
    managed = between(board, "static void managed(const uint8_t* frame,size_t length,int8_t signal,bool byLink,bool old=false) {", "\n}\n")
    taken = between(managed, "    if(h.kind==nodelink::Drone) {", "\n    }\n")
    ordered(taken, "const auto its=deal->seen(deal->place(h.node),at);", "if(byLink && its.live)dronerun::node(frame,length,its.radio,its.apartMs);")            # Likewise, and handed to this board.
    assert "dronerun::line();" in board
    # Its own radios' hearings: for its page, and to be said on.
    hook(run, "    if(sayer.load())skateboard::core::remoteIdHeard()=[](const uint8_t address[6],const uint8_t* messages,std::size_t size) {",
         "const uint32_t now=millis();", "alertrun::drones->heard(address,messages,size,now);",
         "sayer.load(std::memory_order_acquire)->heard(address,messages,size,now);")
    assert "{drones->heard(address,messages,size,millis());}" in source("firmware/s31_43c_manager/main/manager_alerts_run.h")   # Without the memory to say on.
    assert "inbox.store(alertrun::make<lookout::DroneInbox>()," in run and "sayer.store(alertrun::make<lookout::DroneSayer>()," in run
    # Another board's: for its page and to be said on, each with the time it came and whose it is, a node's or a handheld's, and which one's.
    ordered(between(run, "static bool take(", "\n}\n"), "const lookout::DroneWho who(from,frame+5);", "alertrun::drones->heard(said.address,said.pack,said.size,now,who);",
            "if(auto* on=sayer.load(std::memory_order_acquire))on->heard(said.address,said.pack,said.size,now,who);")
    assert "(take(frame,length,lookout::DroneAge::fromNode(radio,apartMs))?fromNodes:refused)" in between(run, "static void node(", "\n}\n")
    # Between it and the handhelds: another board's frame waits for the loop, which takes a handheld's and no other; what
    # it says on is of a drone it told of, and only while it says its alerts and the radio is where they are heard.
    assert "else if(byLink)dronerun::other(frame,length);" in taken and "take(" not in between(run, "static void other(", "\n}\n")
    ordered(between(run, "static void other(", "\n}\n"), "if(!waits)return;", "waits->put(frame,length);")
    assert "on->told(alert.address,lookout::told::hisAlone(alert));" in between(run, "static void told(", "\n}\n")
    ordered(between(run, "static void step(", "\n}\n"), "if(!page.hand(one.from,now)){++notHands;continue;}", "take(one.frame,one.length,lookout::DroneFrom::Hand)", "if(!on || !maySay)return;", "on->step(out,",
            "if(!Radio::send(out,size)){on->notSent();")
    ordered(board, "alertrun::begin(feeds,*wifi,*ble,probers,page.heard());", "dronerun::begin();", "dronerun::told(alert);",
            "dronerun::step(now,page.heard(),paired::run.board().alerts() && !ownradio::away() && !linkAside.load(std::memory_order_relaxed));")
    counts_only(run, "S31DRONES,")
    seen.append('the 4.3" board')
# Its own Bluetooth hands them on through the kit's reader of a report.
assert "if (uuid == 0xFFFA) remoteIdFromService(address, field + 2, size - 2);" in source("kit/include/skateboard/core/ble_report.h")
# What each board sends of a drone is told to the holder, on the page that says what it sends.
page = source("DISCLAIMER.md")
for begins in ("- **SHARE POSITION** says", '**The 4.3" handheld** transmits', "**A powered node** calls"):
    said = " ".join(between(page, begins, "\n\n").split())
    assert "drone" in said and "where it is and where its pilot is" in said, "what it sends of a drone: " + begins
print("drone wiring: a drone's own words are connected in " + ", ".join(seen))
