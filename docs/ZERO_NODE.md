# The ESP32-S31-Zero node: Bluetooth Classic

Lookout's 3.5" handheld and its other nodes hear Bluetooth Low Energy. Older gear uses Bluetooth Classic, which their radio cannot hear: serial
modules, many headsets, car kits, TVs. That includes the modules found inside fuel-pump card skimmers. A Waveshare ESP32-S31-Zero hears both.

It is a node for the 3.5" handheld, or for the [4.3" handheld](BOARD_43.md) if you have one: whichever has your nodes. The 3.5" handheld takes Classic from it
from v0.6.0 on. It does Bluetooth only and leaves the Wi-Fi to the others. As a 3.5" handheld's only node it costs some Wi-Fi: the 3.5" handheld then
shares its time between hearing it and sweeping the channels itself.

## What it tells

- **SKIMMER?**, HIGH: a Classic device whose address is one of those found on fuel-pump skimmers, and which says nothing of what it is.
- **BT SERIAL**, MED: a Classic device still wearing a serial module's factory name, such as HC-05.
- Anything on the watch list, by its address or its name.
- What a drone says of itself over Bluetooth, for [its alert's page](DETECTION_COVERAGE.md#a-drones-page), from build 3112 on.

**SKIMMER? is a question, not proof.** Speed signs, scales, weather sensors, car code readers and hobby projects use the same modules. If a
pump gives you one, pay inside or go elsewhere, and tell the station. Nothing told does not mean the pump is clean: many skimmers use
no Bluetooth, and one set to hide does not answer. [What is matched, and what is missed](DETECTION_COVERAGE.md).

In the BLE list each row says how it was heard: **BLE**, **BT** for Classic, or **BLE+BT** for both.

## It calls out

A Classic device says nothing until it is asked. So with SKIMMER SEARCH on, this node asks every one in range to answer, for about five seconds in
every twelve, and again and again while FIND is open on such a device, whatever PASSIVE SCAN says. Then it makes a short contact with each one that answered without its name, to ask for it, three times
at the most. It does not pair with them or log in. Others can notice it.

SKIMMER SEARCH is in SETTINGS, ALERTS, on the board that has your nodes, and is on from the start. Off, the node calls out for
nothing Classic, and does as PASSIVE SCAN says for Low Energy.

## Put it on the board

1. Plug it into the computer and open the [flasher](https://slickrick773.github.io/lookout/) in desktop Chrome or Edge.
2. Pick **Lookout skimmer node (Waveshare ESP32-S31-Zero)**, Connect, and follow the page.
3. Press RST when it says done.
4. [Pair it](PAIR_YOUR_BOARDS.md) with your other boards, if they are paired.
5. Power it near the 3.5" handheld, or the 4.3" handheld if that has your nodes, with NODES on there. It joins by itself.

After that it takes updates by radio like any node, from the card of either handheld.

## Recording, phone and FIND

From v0.11.0, on either handheld:

- **Recordings** have the Classic devices, as type BT in the WiGLE file.
- **WarDriveGo and Biscuit** get them with the rest.
- **FIND** follows one: NEARBY, BLE, tap a row that says **BT**, FIND. Carry the node with you: the reading says how near the device is to it, not to the
  handheld. While FIND is open the node searches without a
  rest and reads the device as soon as it answers. It reads only while the device answers, which for most is while it is being paired. The node and the
  handheld both need the newest version for that; with an older one on either, a reading comes about every twelve seconds.

## Build it

ESP-IDF 6.1:

```sh
idf.py --preview -C firmware/s31_zero_node -B $PWD/build/s31_zero_node build
```
