# What Lookout looks for, and how sure it is

The list is 383 entries: 267 makers' address blocks, 91 Bluetooth signs, 24 network names and one frame rule. It is in the source:
`firmware/ws_c5_35/src/watchlist_data.h`, `src/ble_watchlist.h` and `src/name_watchlist.h`, where each line says where it comes from.

A match says whose radio is near, or what a thing calls itself. It does not prove what the thing is or what it is doing. Names are
self-reported and can be copied.

- **HIGH, MED**: told at once.
- **Marks the row**: shown in the list and logged, and nobody is told.
- **MAPPED ALPR** and **MAPPED CITY CAM**, an outlined bar on both boards, are none of these: nothing was heard. It says a plate reader, or a police or city camera, in the card's camera file is just ahead ([how](MAPS.md#told-before-you-pass-a-camera)).
- **Trackers** mark the row, and are told once their address has been listed ten minutes and is still heard.
- **Samsara and Motive** are HIGH, and told a pack at a time: the first alerts, those in the ten minutes after it are counted on its line ([below](#samsara-and-motive-told-a-pack-at-a-time)).

## Makers' address blocks

From the IEEE registry. The first bytes of an address name its maker, for Wi-Fi and for a Bluetooth device with a public address.

| What | Told, HIGH | Marks the row |
| --- | --- | --- |
| Plate readers | Flock Safety, Redflex, Elsag, Perceptics, Tattile, Adaptive Recognition (Carmen) | Genetec, Jenoptik, Neology, Elsag Datamat, Selex ES, Kapsch, Ekin, Avigilon Alta, Ubicquia |
| Body and in-car police cameras | Axon, Utility, WatchGuard Video, Digital Ally, Digital Barriers, L-3 Mobile-Vision, Seon, Zepcam, Pro-Vision, VieVu | Safety Vision, Rosco Vision |
| Dash cameras | BlackVue, Thinkware, Netradyne, 70mai, DDPAI, Motive, Nexar, Samsara | Lytx |
| Action cameras | GoPro, Insta360, DJI Osmo | |
| Fixed cameras | | Ring, Blink, Wyze, Arlo, Amcrest, Axis, Uniview, Hanwha, SkyBell, Tiandy, March Networks, Swann, Verkada, Hikvision (one block) and 15 more |
| Drones | Yuneec, Shield AI | DJI, Parrot, Skydio, Teal, Autel |
| Police and trade radios | EF Johnson | Motorola Solutions, Harris, Hytera, Sepura, Tait, Icom, Kenwood and others |
| Radar, lightbars, gunshot sensors | Stalker, Kustom Signals, Decatur, Federal Signal, ShotSpotter | |
| Routers in vehicles | | Cradlepoint, Sierra Wireless, AirLink, Peplink, Inseego, Havis, Gamber-Johnson and others |
| Trains | | Wabtec, Union Pacific, Icomera |
| Ambulance and hospital gear | | Physio-Control |
| Tools | Flipper | |

One of Axon's two blocks is held in the registry by "Private": it is taken for Axon's from what others have heard on it. Adaptive
Recognition makes passport and ID readers too.

A Tattile block says who made the radio, not that it is a plate reader. Tattile's 48 blocks and Yuneec's one were read in Wireshark
4.6.9's copy of the registry.

Trains and medical gear only mark the row: the block says who made the radio, and stations, buses and hospitals have those makers' gear too.

Vehicle routers only mark the row because they are common on any road; Inseego also makes the pocket hotspots carriers sell.

### Samsara and Motive, told a pack at a time

Many work trucks carry Samsara's or Motive's gear, and on a highway they would sound the alert all day. So the first one is told as any HIGH is, and those
that come in the ten minutes after it raise no notice and no sound: ALERTS and HOME have one line for them, SAMSARA x14, which counts addresses, not
trucks (one truck can have several). The next one after those ten minutes alerts again and begins a line of its own. The six latest have a line each,
and those before them share one for each maker.

Each maker has packs of its own: a Motive is never counted on a Samsara line, nor kept quiet by one, so a road with both alerts once for each.

- A line opens its strongest one heard in the last minute, or else its last one heard. ACK on it holds while more join it, and is for that line alone.
- A truck in earshot all the while is not a next one. Gone for two minutes and back, it is.
- One still heard ten minutes after it was first heard is told again, NEAR AGAIN, once, on a line of its own. As with a tracker, that is not proof
  that it follows you: a truck parked beside you does the same. If the list lets go of an address between two hearings, its ten minutes begin anew.
  Unheard for an hour and then back, it is told again.
- Several that stay together are told one after another, each when the notice bar is free, and any other alert takes the bar from them at once.
- Every one is still marked in the lists and written to the card's match log.
- Beside a 4.3" handheld, a 3.5" handheld counts what that board tells it on the same line. A stay that board finds is told on the 3.5" handheld too; where the
  3.5" handheld does not hear the truck itself, its log has one more line for the stay.

Nothing else is grouped: police gear and every other camera are told one by one. The rule is in `src/truck_group.h`.

## Bluetooth signs

Numbers are read in the Bluetooth SIG's published lists unless said. That a number is registered to a maker does not show that a given
product sends it.

| Sign | Shown as | Level | From |
| --- | --- | --- | --- |
| Name beginning `Flock` | FLOCK NAME | HIGH | Self-reported name |
| Name beginning `Pigvision` | FLOCK NAME | MED | Listed by other projects, unproven |
| Name beginning `FS Ext Batte` | FLOCK BATTERY | HIGH | [flock-you's notes](https://github.com/colonelpanichacks/flock-you/blob/main/datasets/firmware_derived_signatures.md) (MIT; facts only) |
| Name beginning `Penguin`; maker 09C8 (Xuntong) | FLOCK BATTERY | MED | The same. The number says who made the radio module, not what it is in |
| A ten-digit name shaped like a dated serial | FLOCK BATTERY | Marks | [ryanohoro.com](https://www.ryanohoro.com/post/spotting-flock-safety-s-falcon-cameras), and the shape counted in flock-you's public rows. About 3 in 100 made-up ten-digit names would fit |
| Services FC81, FE6B, FE6C; maker 034D; name `Axon Device` | AXON GEAR | HIGH | Registered to Axon and to TASER, its earlier name. The maker makes other things than cameras |
| Name beginning `BodyWorn` | BODY CAM | MED | Self-reported name |
| Maker 0D53 (Luxottica) with service FD5F (Meta) | CAM GLASSES | HIGH | Both make the camera glasses |
| Maker 01AB (Meta) with service FD5F (Meta) | CAM GLASSES | MED | One [published capture](https://github.com/NullPxl/banrays) of the camera glasses being switched on. Meta's headsets may send the same. Maker 01AB alone matches nothing |
| Names beginning `Ray-Ban`, `Oakley` | CAM GLASSES | MED | Self-reported name |
| Service FD5F alone | CAM GLASSES | Marks | Phones with Meta's apps are said to send it too |
| Makers 03C2 (Snapchat), 060C (Vuzix), service FE45 | SMART GLASSES | MED | Registered |
| Makers 0D53 (Luxottica), 10F9 (Even Realities) | SMART GLASSES | Marks | Registered |
| Maker 02F2, services FEA5, FEA6 (GoPro); maker 10D7, services FC2D to FC30 (Insta360) | ACTION CAM | HIGH | Registered |
| Maker 1A2B | ACTION CAM | Marks | Registered to no one: one report |
| Maker 036E, services FC70, FC6D (Motive) | MOTIVE | HIGH, a pack at a time | Registered. Which of its products send them is not known |
| Service FFFA (Remote ID) | DRONE ID | HIGH | The open Remote ID standard |
| Maker 08AA (DJI) | DJI GEAR | MED | Registered. On its cameras and controllers too |
| Maker 0E29, services 3080 to 3083, name `Flipper` | FLIPPER | HIGH | Registered number; services compared with [SquachWatch](https://github.com/skizzophrenic/SquachWatch-CYD) |
| Maker 04EC, services FD8E, FE04 (Motorola Solutions) | RADIO | MED | Registered. Shops, hotels and schools use its radios too |
| Maker 0FB2 (PLAUD) | RECORDER | MED | Registered |
| Services FD3A, FD3B, FC2C (Verkada), maker 0D5B (Axis) | CAMERA | Marks | Registered |
| Services 3100 to 3500 | GUNSHOT SENSOR | Marks | Field reports, not registered |
| Names `Meshtastic`, `WardriveESP` | MESHTASTIC, WARDRIVE RIG | Marks | Self-reported name |
| Name beginning `MeshCore-` | MESHCORE | Marks | The start [MeshCore](https://github.com/meshcore-dev/MeshCore) gives its radios' names. Some of its radios say it only when asked, which PASSIVE SCAN does not do |
| Name `QT ` or `DR ` and eight letters or digits | KARR ALARM | Marks | An alarm and immobilizer dealers fit in cars, by the names in [a study of car remotes](https://www.usenix.org/system/files/usenixsecurity26-yu-jerry.pdf). It is in a great many ordinary cars |
| Maker 4D48, name `HMSoft` | BLE SERIAL | Marks | The HM-10 module's datasheet. A hobby part as often as anything else |
| Lovense, Satisfyer, Kiiroo, We-Vibe and Womanizer, Fun Factory, OhMiBod, The Handy, Hismith | ADULT TOY | HIGH | Names from the open buttplug.io device files, maker numbers from the SIG |

### Trackers

| Sign | Shown as |
| --- | --- |
| Apple's message of a thing away from its owner, by the kind it gives | AIRTAG, FIND MY TAG, AIRPODS. An Apple phone, tablet or laptop only marks the row |
| Services FEED, FEEC, FD84 | TILE |
| Services FD5A, FD59 | SMARTTAG |
| Service FCB2; Chipolo's services FE33, FE65 and maker 08C3 | TRACKER |
| Data for service FEAA beginning 40 or 41, with no maker number | FIND HUB TAG |

Ten minutes near you is not proof that a tracker travels with you: one that sits still beside you is told too. A told tracker's page says in how
many places it was heard (HEARD IN), the only sign of travel it gives.

A Find Hub tag changes its address about every 17 minutes in its ordinary mode, and each address is a new row with a clock of its own. So one
that stays is told ten to twenty minutes after it was first heard, and again ten minutes into each later address. Eddystone beacons use the same
service and match nothing.

## Network names

Compared from the start of the name, capitals or not. All HIGH but SPY CAMERA, which is MED, and the fleet dash camera, which only marks the row.

| Names beginning | Shown as |
| --- | --- |
| `AB2-`, `AB3-`, `AB4-`, `AXON-` | BODY CAM |
| `Flock` | FLOCK NAME |
| `Pineapple_` | PINEAPPLE |
| `BlackVue`, `VIOFO`, `70mai`, `Nextbase`, `Thinkware`, `DDPAI`, `Vantrue`, `Rexing`, `ROVE_`, `CarDV`, `DashCam` | DASH CAM |
| `Dash-` and then four digits, nothing more | DASH CAM, marks the row only |
| `GoPro` | ACTION CAM |
| `GHBB-`, `FHBB-`, `BHCC-` | SPY CAMERA |

SPY CAMERA is a small camera made to be hidden, of the kind used with the LookCam app ([who found the names](https://palant.info/2025/09/08/a-look-at-a-p2p-camera-lookcam-app/)). It is
heard by this while it runs its own network, as it does out of the box, and not once it has joined another.

The fleet dash camera is Surfsight's AI-12, which names its hotspot `Dash-` and the last four digits of its own number
([its maker's help page](https://kb.surfsight.net/hc/en-us/articles/360019637380-Troubleshooting-WiFi-and-Hotspot-Issues)). There are many on a road, so it is marked and logged, not told.

A renamed camera is not caught, and a home network somebody named so is.

**FLOCK WI-FI** is not a name but how a device asks for a network: any network at all, from an address block of the module Flock's cameras are
said to use (Liteon, 22 blocks). MED when the request's fields are also in the order theirs are; otherwise it marks the row, since laptops carry
Liteon too (`src/flock_probe.h`; facts from flock-you's published notes).

**The frame rule** is Remote ID in a Wi-Fi beacon: DRONE ID, HIGH.

### A drone's page

A drone that broadcasts Remote ID says its serial number, its place, its height and speed, and where its pilot is or where it took off. Its alert's page
shows them, places as a distance and a direction. All of it is the drone's own word and can be made up.

- **Heard by the board itself, or by a radio node** from build 31 on (3112 on an ESP32-S31-Zero). With older nodes the alert comes without them.
- **By Wi-Fi** a drone sends all of it together: the page is full at once.
- **By Bluetooth** it sends one piece at a time, and a C5 board or node takes one piece from each three-second pass. The page fills over about half a minute to a
  minute, and a drone that goes by may never fill it. The Zero and the 4.3" handheld take every piece, so it is seconds there.
- Bluetooth's long-range broadcasts are not heard.
- With a [4.3" handheld](BOARD_43.md), a 3.5" handheld that shares its position with it (SHARE POSITION) hands on what it heard, and gets the page of a drone that board told of.
- The page does not say how old the words are. A node drops what it could not hand over in ten seconds, a 3.5" handheld in fifteen, since its own round of the
  channels can take thirteen. So a place can be that old when it comes, and a few seconds older on a 3.5" handheld that has it by way of the 4.3" handheld.
- So that the drone does not jump back to where it had been, a place from another board is passed over for a while after the one shown came, since that one may
  be newer: a C5 node's for four seconds, or ten if the node did not reach the board a moment before; a Zero's for ten; the 4.3" handheld's on a 3.5" handheld for ten;
  a 3.5" handheld's on the 4.3" handheld for fifteen. The node whose place is shown gives its next one at once; another node that hears the same drone waits its four or
  ten seconds. With two 3.5" handhelds handing the same drone on to a 4.3" handheld, the last to come is shown, and it can be the older of the two. On a 3.5" handheld that
  has the drone by way of the 4.3" handheld it can also jump back a little now and then.
- So a place can stay on the page after the drone has flown on. When the board itself, or the node whose place is shown, no longer hears the drone, the next
  place shown is the first to come after that wait. If every round brings one, that is up to some seven seconds with a C5 node, twenty with a Zero, thirty-five
  on the 4.3" handheld with only a 3.5" handheld, and thirty on a 3.5" handheld that has it by way of the 4.3" handheld. But by Bluetooth a C5 node or a 3.5" handheld takes one
  piece at a time, often not the place, and it can then be a minute or more. When nothing hears the drone any more, its last place stays.
- LAST HEARD on that page is when the drone was heard, not how old its place is. On a 3.5" handheld whose page says HEARD BY 4.3" HANDHELD it is when the 4.3" handheld told
  it of the drone, and the place may be newer.
- None of it is written to the card or sent to the phone. A node hands it on in the clear unless your boards are [paired](PAIR_YOUR_BOARDS.md); the drone itself
  says it in the clear to everyone.

## Your own list

Up to 32 names and addresses from a file on the card ([how](WATCH_NAMES.md)), told HIGH as MY LIST. Tried against networks, Bluetooth
devices, what devices ask for and, by address alone, the devices joined to a network (CLIENTS). Lookout's own list is not tried against
CLIENTS. The switches for kinds of alert do not touch yours, and MINE keeps a device quiet. When something is on both lists it is shown as
MY LIST. An alert of Lookout's own, HIGH or MED, never waits behind one of yours: yours has the bar when no other is up, and gives it up
when one of Lookout's comes. A plain notice takes the bar from yours too, so none waits behind it to hold up an alert; yours comes back
after, without another sound, unless it was up four seconds. Something on both lists keeps the place of Lookout's own alert and its time on
the bar, four seconds for a MED and ten for a HIGH, also when another board on v0.9.0 told of it. All are listed in ALERTS.

## Told from the air, not from the list

`src/air_alerts.h` reads three things from the frames themselves, and two more where a node has Bluetooth Classic. None proves an attack.

- **PWNAGOTCHI**, MED: its beacon, known by its fixed sender. The sender can be copied. A radio node tells of one it hears, from build 30 on.
- **DEAUTH FLOOD**, HIGH: thirty disconnect frames aimed at one network inside five seconds. A frame its sender only repeated counts once. It is one network's run, not a sum
  across unrelated ones, and the address shown is that network's, not the sender's.
  A radio node on its round tells of one too, from build 30 on: the five seconds are then those it listened on that channel. A slow run can pass it by.
- **EVIL TWIN**, MED (`src/twin_watch.h`): an open network wearing a locked one's name, on the same channel or another. Both must be heard within
  a minute of each other, and it is told only if the open one is still beside you thirty seconds after the two were found: one you only drive past is not.
  Two at once are told ten seconds apart. Once told, a name is left alone until an hour has gone by without it, or the board restarts.
  - Not told: a name open from two boxes within ten minutes, which is a provider's hotspots or a chain's guest network; and an open and a locked
    one by the same maker (the same first three bytes of the address), which is most often one owner's two.
  - So it stays silent for a false network sent from two radios, or one that copies the real one's maker. A single guest network from
    another maker's box, wearing a locked one's name, is still told.
- **SKIMMER?**, HIGH (`src/skimmer.h`): a Bluetooth Classic device that says no kind of itself ("uncategorized") at an address of the serial modules
  the Bluetana study found in fuel-pump skimmers: 00:06:66, 98:D3:31, 98:D3:35, or one shaped like a date (20:YY:MM), which no maker holds in the
  registry copy read on 2026-12-28. Speed signs, scales, weather sensors and car code readers use the same modules. It needs an ESP32-S31-Zero node
  and SKIMMER SEARCH on: that node calls out for five seconds in about every twelve, whatever PASSIVE SCAN is, and then asks each device that answered without its whole name for it. One set not
  to answer is not heard at all.
- **BT SERIAL**, MED (`src/serial_module.h`): a Bluetooth Classic device wearing a serial module's factory name, whole and to the letter: HC-05, HC-06,
  linvor, JDY-31-SPP, and RNBT-, RN42- or FireFly- with four figures. 36 of the study's 64 skimmers still had theirs; so does many a hobby part. Where both
  hold, SKIMMER? is told alone. Older modules do not put their name in the answer, so the
  node asks for it: a short contact with that device, three times at the most. Its switch is RADIOS + TOOLS.

A Bluetooth Classic device is also tried against the list below, by its address and its name, as one on low energy is; its row says BT.

## Heard on earlier drives

An alert's DETAILS says so when the same thing was told on a drive before this one: EARLIER, on how many, and LAST MET, the day of the last.
Seeing a thing again is not proof that it follows you: a neighbour's camera is met every day.

- Kept: HIGH and MED alerts of recordings whose date was known and that got at least 500 metres, in a straight line, from where they first had
  a GPS fix. A drive that loops back home counts; a recording left running in a parked car does not. Not DEAUTH FLOOD or PWNAGOTCHI, whose
  address is not their own. Not what [your own watch names](WATCH_NAMES.md) told, so that a broad one does not push cameras and trackers out. Not said
  of a thing marked MINE. How an alert is told, how loud and in which order are as without it.
- It starts empty, and the latest recording counts only once the next has begun or the board has restarted.
- A device that changes its address is a new one each time: most trackers and phones. No line means not known, not never met.
- It is one file, `Lookout/Met before.bin`: a number made from each address, not the address, and the drive's start. No name and no place. Delete it in
  FILES to forget all of it. Deleting a drive, or DELETE OLD LOGS, leaves it.
- The newest 2,048 entries are looked through on the 3.5" handheld and 4,096 on the 4.3" handheld, fewer when memory is short: about the last 43 and 87
  drives at 47 things a drive. Where the file holds more than that, the count has a plus, as in 43+ DRIVES: there may have been more.
- Each board has its own, on its own card.

## What it misses

- Hikvision's other blocks, Dahua and EZVIZ: too many blocks for the list.
- TP-Link, Amazon, Google, Anker, Ubiquiti, Garmin and Nest make too much else for their address to mean a camera.
- A dash camera on a general Wi-Fi chip whose network was renamed.
- We-Vibe, Lelo, Svakom, Magic Motion and some of Kiiroo's toys name themselves in ordinary words, which would cry wolf.
- Meta's general maker number: its headsets send it too.
- Bluetooth Classic, without an [ESP32-S31-Zero node](ZERO_NODE.md): the C5's radio cannot hear it. The fuel-pump skimmers found by the Bluetana study (USENIX Security 2019) used it.
- With PASSIVE SCAN on, Lookout asks for no scan response, and newer Flock battery packs may put their sign there.
- A device that changes its address is a new device: Lookout does not join the two.

## How it was tested

Every rule has desk tests with made-up names and locally administered addresses. 307 of the 314 rules the list held at v0.1.0 were also sent over
the air by [Skinwalker](https://github.com/slickrick773/skinwalker) and matched here. That proves the rule, not that the real thing sends the sign. On rides, dash
cameras, vehicle routers, an action camera, a Flipper and a drone's Remote ID have been told.
