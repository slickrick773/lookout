# Lookout on the 4.3" handheld

The big screen for the car or the desk: a Waveshare ESP32-S31-Touch-LCD-4.3C, 800 by 480. **It runs on its own.**

![HOME with nothing else on](releases/v0.10.0/alone-home.png)

**Alone** it lists Wi-Fi on 2.4 GHz and Bluetooth, alerts on what is on the watch list, and has FIND, RADAR and SPECTRUM.
There is nothing to set up: flash it and turn it on. With no node on, Home says 2.4 ONLY.

**You can wardrive with it alone,** with WarDriveGo or Biscuit on your phone: it streams what it hears, and the phone adds the place and keeps the log. It needs no GPS and no card
for this. [How to turn it on](../README.md#wardrive-with-your-phone).

**With more boards** it does more. Radio nodes give it 5 GHz. Recording on its own card, following you on the map and warning before mapped cameras need a GPS fix, which a 3.5" handheld close by
gives it. Without one you can still wardrive with WarDriveGo or Biscuit.

![HOME, DRIVE on a map, NODES and RADAR](releases/v0.11.0/board-sheet.png)

Here it has nodes and a 3.5" handheld beside it. Desk drawings: the devices and the drive are made up. The map is downtown Chicago, © [OpenStreetMap](https://www.openstreetmap.org/copyright) contributors.

## What it needs

| For | You need |
| --- | --- |
| Alerts from Bluetooth, SPECTRUM on 2.4 GHz | The board alone |
| The Wi-Fi list, CLIENTS, PROBES and Wi-Fi alerts, 2.4 GHz | The board alone; with radio nodes on, they do it and hear far more |
| Wardriving with WarDriveGo or Biscuit | The board and your phone, which adds the place |
| 5 GHz networks in the lists, alerts and recordings | A radio node with 5 GHz, or a Lookout 3.5" handheld close by with NODES and SHARE POSITION on and TAKE ALL off |
| 5 GHz on SPECTRUM and FIND | A radio node with 5 GHz on build 28 or later, such as the XIAO ESP32-C5, or that same 3.5" handheld |
| A place, a recording, the map following you | A Lookout 3.5" handheld with a GPS fix, NODES + PHONE, SHARE POSITION on, close by |
| Fuel-pump skimmers' radios and other Bluetooth Classic devices | An [ESP32-S31-Zero node](ZERO_NODE.md) |
| Recordings, logs, updates by card | A microSD card |
| Makers' names, the map | Files you put on that card: [names](#makers-names), [maps](MAPS.md) |

With no node on for ten seconds, the board scans Wi-Fi itself and Home says 2.4 ONLY. It has no 5 GHz, and it stops as soon as a node
joins or a 3.5" handheld hands over what it scans. A recording's Wi-Fi rows still need a 3.5" handheld with a fix close by, for the place.

## Put it on the board

1. Plug the board into the computer and open the flasher in desktop Chrome or Edge.
2. Pick the pack: **Lookout 4.3" handheld**.
3. **Connect**, and choose **USB Single Serial** in the list. The page reads the board and changes nothing.
4. Check the address, type its last three bytes, tick that this is the board, and write. If the board had other firmware, tick that you
   mean to give it the pack's layout too.
5. Leave the cable in until it says done. The board starts by itself.

It takes a few minutes. The page saves the board's first 64 KB to your downloads first; that file holds its settings, so keep it private.

## Set it up

**On its own:** turn it on. That is all. A card is optional: it holds the makers' names, updates and logs.

**With nodes, or a 3.5" handheld beside it:**

1. Card in, power on.
2. On the board: **NODES** is already on when it is new (SETTINGS, NODES + PHONE). Nodes with no board yet join as they call in, up to 32 of them.
3. On the 3.5" handheld: SETTINGS, NODES + PHONE. Turn on **SHARE POSITION**, and **NODES** under FLEET. Both are off on a new 3.5" handheld, and it needs both. Leave
   TAKE ALL off. It then works as one of the board's nodes: it hands over the networks, Wi-Fi devices and
   Bluetooth devices it hears, and is counted on the board's NODES page. Your other nodes go to the board.
4. If the 3.5" handheld runs your nodes now and you want the board to: **TAKE ALL** on the board. Leave it off on the 3.5" handheld.

5. **Pair your boards**, so that only they can read and command each other: [how](PAIR_YOUR_BOARDS.md).

**It talks by radio, and until it is paired anyone can read it.** The board says each alert out loud for the 3.5" handhelds beside it, with the address
and name of what it found, and what a drone it found broadcasts about itself; SEND ALERTS, on the PAIRING page, switches that off. Unpaired, it follows a 3.5" handheld with SHARE POSITION on that it hears, whosever it is, so near other people's Lookouts its REC could ask
somebody else's 3.5" handheld to record. [What it sends](../DISCLAIMER.md#what-it-sends).

A 3.5" handheld unheard for thirty seconds drops off the count, and comes back by itself. With the board gone for
half a minute, the 3.5" handheld runs the nodes again.

<a id="what-is-different-from-the-handheld"></a>

## What is different from the 3.5" handheld

- **DRIVE.** The way you drove on a map, if the card has one ([more](#the-line-the-flag-and-the-bar)). REC asks the 3.5" handheld to record, and the board records with it:
  each keeps its own file on its own card. Without a 3.5" handheld's place, the board records no networks
  and no devices. Alerts are still written to its log, with no place.
- **SPECTRUM.** 2.4 GHz from the board's own radio. For 5 GHz it borrows one node while the page is open and gives it back
  after. That takes two Wi-Fi nodes, as one is always left scanning; an ESP32-S31-Zero does not count. The phone link pauses while the page is open.
- **FIND.** 2.4 GHz with the board's own radio, 5 GHz through a borrowed node. A Bluetooth device is followed by the board's own
  Bluetooth, as on the 3.5" handheld: one that only a node can hear says NOT HEARD. Signal only: no bearing.
- **RADAR.** How near, not which way.
- **CAPTURE.** What is on channel 1 only, where the board and its nodes meet. Management and data frames, as on the 3.5" handheld.
- **Air alerts.** An evil twin is told from what the nodes hear, the open network and the locked one on any channels. A deauth flood
  and a Pwnagotchi are told from what the C5 nodes hear, on any channel, from node build 30 on, and from what the board itself hears on
  channel 1. With a 3.5" handheld as its node, what the 3.5" handheld hears of them on other channels is told here too, its row saying 3.5" WIFI.
- **Battery percent.** It is worked out for a 1,000 mAh battery, the one sold with the board. With another size it will be off.
- **CHARGE MODE.** Hold BOOT for three seconds, then let go. The board restarts to a battery page alone, radios off, and the screen goes
  dark after fifteen seconds; a tap lights it. BACK TO LOOKOUT, or a press of BOOT, brings Lookout back. Stop a recording first. The board
  charges in ordinary use too.
- **BATTERY** (the size of the battery), **SHARE POSITION** and the **Chameleon Ultra** are the 3.5" handheld's alone and not offered here.
- **ROTATION** turns the screen upright, as on the 3.5" handheld: SETTINGS, DISPLAY.

Everything else is the 3.5" handheld's own pages.

## Makers' names

`vendors.bin` is a phone book. The first part of a device's address says which company made it, and this file turns that number
into a name, so VENDOR says a company and not UNKNOWN. Each board reads its own card, so this board's card needs a copy too.

Get `lookout-VERSION-card.zip` from the release and unzip it on the computer. Copy the files inside its folder, not the folder, to the card's
top folder. Restart the board. Phones and many other
devices make up a new address every so often; nobody's name is in the book for those, and they stay UNKNOWN. Alerts and scans do
not need the file. More: [Vendor names from the card](VENDOR_NAMES.md).

## Maps

The map under your drive is a file you make once on a computer and put on this board's card, in its `maps` folder. The same file works in
the 3.5" handheld, on the 3.5" handheld's own card. [How to make one](MAPS.md)

SETTINGS, ABOUT lists the maps it found. A drive too long to show whole is followed instead, and the page says so. Past the map's
edge it says NO MAP PACK COVERS THIS PLACE, and your way is not drawn until you are back on the map.

## Mapped cameras

The map can also mark where volunteers have put plate readers, police cameras and city cameras on OpenStreetMap. That is one more file for the card:
[what a mark means, and how to make the file](MAPS.md#cameras-on-the-map). This board needs v0.8.0 or later for the plate readers and v0.9.0
for the police and city cameras.

From v0.9.0 a bar tells you when one is just ahead: MAPPED ALPR for a plate reader, MAPPED CITY CAM for a police or city camera. It plays the
3.5" handheld's notes too, and goes by where the 3.5" handheld says it is.
[When it tells you, and how to switch it off](MAPS.md#told-before-you-pass-a-camera).

## The line, the flag and the bar

This board has no GPS. What DRIVE shows, and the bar for a mapped camera, go by where the 3.5" handheld says it is, by radio, and the board hears only
part of that.

- **The flag** stands where the 3.5" handheld was last heard while it recorded. If the last part of a drive was not heard, the line and the flag stop short of
  the end. The drive the 3.5" handheld saved on its own card is not cut short.
- The line and the flag stay until the 3.5" handheld is about 500 feet from where it was first heard after the drive.
- A new recording takes the flag away. The old line stays until the new one has its first GPS place.
- With nothing recorded it draws a line too, where the 3.5" handheld shows only you.
- **The dot** can also mean that the 3.5" handheld has not been heard for thirty seconds.
- **The bar** can come later than the 3.5" handheld's, and just after a turn it can miss a reader or tell of one on the road you left. With no 3.5" handheld near, or
  one with no GPS fix or with NODES or SHARE POSITION off, it tells nothing.

## Updates

- **Nodes:** NODES, UPDATE. The board sends them the signed image from its card, by radio, one at a time. The images are in the same
  card pack as the [makers' names](#makers-names).
- **The board:** SETTINGS, NODES + PHONE, BOARD UPDATE. CHECK CARD looks for `lookout_board_1.upd` and
  `lookout_board_1.bin` in the card's top folder. CHECK ONLINE uses the Wi-Fi in your keys file, 2.4 GHz only.

Only an image signed with Lookout's key is taken. Stop a recording first: an update is refused while one runs. The new image
starts on trial, and if the screen, the node link and, for an update from the card, the card do not all come up, the board goes back to the old one by
itself after three minutes. Leave the card in if the update came from it.

## Sending a drive

FILES, DRIVES, tap the drive, SEND. The keys file is the 3.5" handheld's, on this board's card ([sending recordings](UPLOADS.md)); the network has to be
2.4 GHz.

- An eleven-minute drive took about four minutes to three services.
- The board does not restart, but its nodes pause until the sending is over: nothing is listed, recorded or told. They come back by themselves.
- Each drive is remembered for each service. If one of them fails, SEND again sends only what is still owed.
- NOT JOINED: the network is out of reach, only on 5 GHz, or the password is wrong. SETTINGS, UPLOAD, WI-FI + KEYS, then SAVE.

## If something looks wrong

| What you see | What it is |
| --- | --- |
| No 5 GHz networks, Home says 2.4 ONLY | No node has joined and no 3.5" handheld is handing over its scan: the board is scanning for itself. Look at NODES, and at SHARE POSITION on the 3.5" handheld. |
| REC does not start | No 3.5" handheld with a fix is heard. With more than one on, the board takes one that has a fix. |
| 3.5" HANDHELD NOT PAIRED | A 3.5" handheld near it has no key, or not yours: [pair it](PAIR_YOUR_BOARDS.md#a-new-handheld-when-your-boards-are-already-paired). |
| The 3.5" handheld is not heard after pairing | Only one of the two has the key, or their six digits differ. Look at PAIRING on both. |
| The count goes up and down by one | The 3.5" handheld is at the edge of range. |
| Lit screen, no picture | Unplug it and plug it in again. |

## Build it

ESP-IDF 6.1, and nothing to choose:

```sh
idf.py --preview -C firmware/s31_43c_manager -B $PWD/build/s31_43c build
```
