# Lookout on the 4.3" board

The big screen for the car or the desk: a Waveshare ESP32-S31-Touch-LCD-4.3C, 800 by 480. It runs the radio nodes, shows
Lookout's pages with room to read them, and draws your drive on a map.

![HOME, DRIVE on a map, NODES and RADAR](releases/v0.6.1/board-sheet.png)

Desk drawings: the devices and the drive are made up. The map is downtown Chicago, © [OpenStreetMap](https://www.openstreetmap.org/copyright) contributors.

It works beside a Lookout handheld and does not replace one. It has no GPS: where it is comes from the handheld.

## What it needs

| For | You need |
| --- | --- |
| Alerts from Bluetooth, SPECTRUM on 2.4 GHz | The board alone |
| The Wi-Fi list, CLIENTS, PROBES and Wi-Fi alerts, 2.4 GHz | The board alone; with radio nodes on, they do it and hear far more |
| 5 GHz networks in the lists, alerts and recordings | A radio node with 5 GHz, or a Lookout handheld close by with NODES and SHARE POSITION on and TAKE ALL off |
| 5 GHz on SPECTRUM and FIND | A radio node with 5 GHz on build 28 or later, such as the XIAO ESP32-C5, or that same handheld |
| A place, a recording, the map following you | A Lookout handheld with a GPS fix, NODES + PHONE, SHARE POSITION on, close by |
| Fuel-pump skimmers' radios and other Bluetooth Classic devices | An [ESP32-S31-Zero node](ZERO_NODE.md) |
| Recordings, logs, updates by card | A microSD card |
| Makers' names, the map | Files you put on that card: [names](#makers-names), [maps](#maps) |

With no node on for ten seconds, the board scans Wi-Fi itself and Home says 2.4 ONLY. It has no 5 GHz, and it stops as soon as a node
joins or a handheld hands over what it scans. A recording's Wi-Fi rows still need a handheld with a fix close by, for the place.

## Put it on the board

1. Plug the board into the computer and open the flasher in desktop Chrome or Edge.
2. Pick the pack: **Lookout 4.3" board**.
3. **Connect**, and choose **USB Single Serial** in the list. The page reads the board and changes nothing.
4. Check the address, type its last three bytes, tick that this is the board, and write. If the board had other firmware, tick that you
   mean to give it the pack's layout too.
5. Leave the cable in until it says done. The board starts by itself.

It takes a few minutes. The page saves the board's first 64 KB to your downloads first; that file holds its settings, so keep it private.

## Set it up

1. Card in, power on.
2. On the board: **NODES** is already on when it is new (SETTINGS, NODES + PHONE). Nodes with no board yet join as they call in, up to 32 of them.
3. On the handheld: **SHARE POSITION** on, TAKE ALL off. It then works as one of the board's nodes: it hands over the networks, Wi-Fi devices and
   Bluetooth devices it hears, and is counted on the board's NODES page. Your other nodes go to the board.
4. If the handheld runs your nodes now and you want the board to: **TAKE ALL** on the board. Leave it off on the handheld.

5. **Pair your boards**, so that only they can read and command each other: [how](PAIR_YOUR_BOARDS.md).

**It talks by radio, and until it is paired anyone can read it.** The board says each alert out loud for the handhelds beside it, with the address
and name of what it found; SEND ALERTS, on the PAIRING page, switches that off. Unpaired, it follows a handheld with SHARE POSITION on that it hears, whosever it is, so near other people's Lookouts its REC could ask
somebody else's handheld to record. [What it sends](../DISCLAIMER.md#what-it-sends).

A handheld unheard for thirty seconds drops off the count, and comes back by itself. With the board gone for
half a minute, the handheld runs the nodes again.

## What is different from the handheld

- **DRIVE.** The way you drove on a map, if the card has one. REC asks the handheld to record, and the board records with it:
  each keeps its own file on its own card. Without a handheld's place, the board records no networks
  and no devices. Alerts are still written to its log, with no place.
- **SPECTRUM.** 2.4 GHz from the board's own radio. For 5 GHz it borrows one node while the page is open and gives it back
  after. The phone link pauses while the page is open.
- **FIND.** 2.4 GHz with the board's own radio, 5 GHz through a borrowed node. Signal only: no bearing.
- **RADAR.** How near, not which way.
- **CAPTURE.** What is on channel 1 only, where the board and its nodes meet. Management and data frames, as on the handheld.
- **Air alerts.** An evil twin is told from what the nodes hear, on any channel. A deauth flood
  and a Pwnagotchi are told from what the C5 nodes hear, on any channel, from node build 30 on, and from what the board itself hears on
  channel 1. With a handheld as its node, what the handheld hears of them on other channels is told here too, its row saying HAND.
- **Battery percent.** It is worked out for a 1,000 mAh battery, the one sold with the board. With another size it will be off.
- **CHARGE MODE.** Hold BOOT for three seconds, then let go. The board restarts to a battery page alone, radios off, and the screen goes
  dark after fifteen seconds; a tap lights it. BACK TO LOOKOUT, or a press of BOOT, brings Lookout back. Stop a recording first. The board
  charges in ordinary use too.
- **ROTATION**, **SHARE POSITION** and the **Chameleon Ultra** are the handheld's alone and not offered here. The screen is always wide.

Everything else is the handheld's own pages.

## Makers' names

`vendors.bin` is a phone book. The first part of a device's address says which company made it, and this file turns that number
into a name, so VENDOR says a company and not UNKNOWN. Each board reads its own card, so this board's card needs a copy too.

Get `lookout-VERSION-card.zip` from the release and unzip it on the computer. Copy the files inside its folder, not the folder, to the card's
top folder. Restart the board. Phones and many other
devices make up a new address every so often; nobody's name is in the book for those, and they stay UNKNOWN. Alerts and scans do
not need the file. More: [Vendor names from the card](VENDOR_NAMES.md).

## Maps

The map is a file of small square pictures on the card, like tiles on a floor. The board works out where you are and lays down the
tiles for that spot. It has no internet map to fall back on: no tiles for a place, no map there. Your way is still drawn, with nothing under it.

None comes with Lookout, because everybody drives somewhere else. You make your own once, on a computer, free:

1. **Get the map's data.** Download your state or country as an `.osm.pbf` file from
   [Geofabrik](https://download.geofabrik.de/). It is OpenStreetMap's data, which anyone may use if they say whose it is; the
   board's page does.
2. **Pick your area.** Four numbers, in degrees: its south, west, north and east edges. On
   [openstreetmap.org](https://www.openstreetmap.org/export), Export shows them for what is on the screen.
3. **Set up the tool, once.** It needs the cairo library: `brew install cairo pkg-config` on a Mac,
   `sudo apt install python3-venv libcairo2-dev pkg-config` on Ubuntu. Then, in a copy of this repository:

   ```sh
   python3 -m venv build/map-tools
   . build/map-tools/bin/activate
   python3 -m pip install numpy pycairo
   ```

4. **Make the map.** The board needs v0.7.0 or later to read it. With the card in the computer:

   ```sh
   python3 tools/make_map.py illinois-latest.osm.pbf "CHICAGO" --box 41.80 -87.75 41.95 -87.58 --card /Volumes/CARD
   ```

   Put your own file, map name, four numbers and card in place of these. It draws the map, puts it on the card as
   `maps/chicago.map` and reads it back. A state's file takes a few minutes, and while it draws it needs about thirty times the
   map's room on the computer: a wide map of 10,187 squares came to 51 MB, and to 1.3 GB on the way.
5. **Eject the card**, put it in the board, and restart the board.

A map made before as a folder still works where it is; if the card has the same place as a file too, the file is used. To make one file of it:
`python3 tools/map_pack.py pack chicago`, then put `chicago.map` in the card's `maps` folder and take the old folder off.

SETTINGS, ABOUT lists the maps it found, up to sixteen. If DRIVE says NO MAP ON THE CARD, the map is in the wrong place: it belongs in the
card's `maps` folder. If it
says NO MAP PACK COVERS THIS PLACE, you are outside the area you picked.

## Updates

- **Nodes:** NODES, UPDATE. The board sends them the signed image from its card, by radio, one at a time. The images are in the same
  card pack as the [makers' names](#makers-names).
- **The board:** SETTINGS, NODES + PHONE, BOARD UPDATE. CHECK CARD looks for `lookout_board_1.upd` and
  `lookout_board_1.bin` in the card's top folder. CHECK ONLINE uses the Wi-Fi in your keys file, 2.4 GHz only.

Only an image signed with Lookout's key is taken. Stop a recording first: an update is refused while one runs. The new image
starts on trial, and if the screen, the node link and, for an update from the card, the card do not all come up, the board goes back to the old one by
itself after three minutes. Leave the card in if the update came from it.

## Sending a drive

FILES, DRIVES, tap the drive, SEND. The keys file is the handheld's, on this board's card ([sending recordings](UPLOADS.md)); the network has to be
2.4 GHz.

- An eleven-minute drive took about four minutes to three services.
- The board does not restart, but its nodes pause until the sending is over: nothing is listed, recorded or told. They come back by themselves.
- Each drive is remembered for each service. If one of them fails, SEND again sends only what is still owed.
- NOT JOINED: the network is out of reach, only on 5 GHz, or the password is wrong. SETTINGS, UPLOAD, WI-FI + KEYS, then SAVE.

## If something looks wrong

| What you see | What it is |
| --- | --- |
| No 5 GHz networks, Home says 2.4 ONLY | No node has joined and no handheld is handing over its scan: the board is scanning for itself. Look at NODES, and at SHARE POSITION on the handheld. |
| NO HANDHELD HEARD | SHARE POSITION is off on the handheld, or it is too far away. |
| REC does not start | No handheld with a fix is heard. With more than one on, the board takes one that has a fix. |
| HANDHELD NOT PAIRED | A handheld near it has no key, or not yours: [pair it](PAIR_YOUR_BOARDS.md#a-new-handheld-when-your-boards-are-already-paired). |
| The handheld is not heard after pairing | Only one of the two has the key, or their six digits differ. Look at PAIRING on both. |
| The count goes up and down by one | The handheld is at the edge of range. |
| Lit screen, no picture | Unplug it and plug it in again. |

## Build it

ESP-IDF 6.1, and nothing to choose:

```sh
idf.py --preview -C firmware/s31_43c_manager -B $PWD/build/s31_43c build
```
