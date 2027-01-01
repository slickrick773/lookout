# Lookout

They have been watching you for years. Lookout watches back.

A handheld that listens to Wi-Fi and Bluetooth and tells you when a plate reader, camera, tracker or drone it knows is near.
It says what matched and why. A match is a reason to look, not proof.

**It runs on two handhelds, the 3.5" and the 4.3". You need only one: each works on its own.**

**[Flash it from a computer](https://slickrick773.github.io/lookout/)** (desktop Chrome or Edge, not a phone) · [Make a map](https://slickrick773.github.io/lookout/maps/) · [Release notes](docs/releases/v0.11.0.md) · [All files of v0.11.0](../../releases/latest) (to start you do not need them) · [Watch the film](https://slickrick773.github.io/lookout/film/lookout-0.3.0-portrait.mp4) (51 s, no sound)

<p align="center">
<img src="docs/releases/v0.3.0/home.png" width="24%" alt="The 3.5&quot; handheld's Home: a plate reader heard nearby, and what else is around">
<img src="docs/releases/v0.10.0/alone-home.png" width="60%" alt="The 4.3&quot; handheld's Home, on its own: the same alerts on a bigger screen">
</p>
<p align="center"><sub>HOME on the 3.5" handheld, and on the 4.3" handheld running alone. Drawn from the real pages, with made-up devices.</sub></p>

## Pick your handheld

| On its own | 3.5" handheld | 4.3" handheld |
| --- | --- | --- |
| Board | [Waveshare ESP32-C5-Touch-LCD-3.5](https://www.waveshare.com/esp32-c5-touch-lcd-3.5.htm) | [Waveshare ESP32-S31-Touch-LCD-4.3C](https://www.waveshare.com/esp32-s31-touch-lcd-4.3c.htm) |
| Wi-Fi | 2.4 and 5 GHz | 2.4 GHz |
| Bluetooth, alerts, the watch list | Yes | Yes |
| FIND, RADAR, SPECTRUM, the lists | Yes | Yes |
| **Wardrive with your phone,** in WarDriveGo or Biscuit | Yes | Yes, no GPS needed: the phone has one |
| GPS | Add one | No |
| Records drives on its own card, follows you on a map, warns before a mapped camera | Yes, with the GPS and a card | No: these need your position |
| Good for | Carrying, and drives without a phone | The car or the desk |

**You can wardrive with the 4.3" handheld alone.** It streams the Wi-Fi networks and Bluetooth devices it hears to WarDriveGo or Biscuit, and the phone adds the place
and keeps the log. [Turn it on](#wardrive-with-your-phone). Alone, its Wi-Fi is 2.4 GHz only.

**What the 4.3" handheld lacks, other boards can add.** [Radio nodes](#if-you-add-boards) give it 5 GHz. A 3.5" handheld close by gives it your position, and with
that it records, follows you on the map and warns before mapped cameras too. [More on the 4.3" handheld](docs/BOARD_43.md).

## Start here

The same three steps for either handheld:

1. **Get the board:** one of the two above. It is all you need to scan and get alerts.
2. **Flash it:** plug it into a computer, open the [flasher](https://slickrick773.github.io/lookout/), pick your handheld and follow the steps.
3. **Turn it on.** The 3.5" handheld wants a press of RST after flashing; the 4.3" one starts by itself. It starts listening.

**To record your drives on the 3.5" handheld** add both: a microSD card formatted FAT32 (cards over 32 GB usually come as exFAT, which it cannot read), and a
[Waveshare LC76G GPS](https://www.waveshare.com/lc76g-gnss-module.htm) on the board's I2C header: four wires,
VCC to 3V3, GND to GND, SDA to SDA and SCL to SCL.
Without a GPS fix no network is written, because a row needs a place and a time.

**To see a map, and be told before you pass a mapped camera,** you need those two and the map files. You make them once, free,
on a web page: [the map maker](https://slickrick773.github.io/lookout/maps/), in Chrome or Edge on a computer. [How](docs/MAPS.md).

**A battery for the 3.5" handheld** is optional. Lookout charges it at 200 mA, so it must be one whose maker allows 200 mA or more: look on the
battery or its data sheet. If yours is 3,000 mAh or more and its maker allows 400 mA, SETTINGS, BATTERY, SIZE has LARGE, which charges at 400 mA.
Never pick LARGE for a smaller one: it can overheat. The board cannot tell which battery it has, so go back to SMALL before you fit a smaller one.
([More](docs/SETTINGS.md#battery-on-the-handheld)) There is [a printed case](https://github.com/slickrick773/waveshare-c5-35-battery-case) for it too
([MakerWorld](https://makerworld.com/en/models/3871491-battery-case-for-waveshare-esp32-c5-touch-lcd-3-5)).

**Stuck?** [Open an issue](../../issues) and say which board, which version (SETTINGS, ABOUT) and what the screen says.

## Two ways it finds a camera

- **It hears it:** the camera's Wi-Fi or Bluetooth, when you are near.
- **It is on your map:** with your position and [a file you make](docs/MAPS.md), it warns you before a plate reader, police camera or city camera that
  volunteers have mapped, even one that sends nothing.

A silent camera that nobody has mapped gets past both, so no alert does not mean that nothing is there.

## What it looks for

Both handhelds look for the same things: 379 entries on [the watch list](docs/DETECTION_COVERAGE.md): 264 makers' address blocks, 91 Bluetooth signs, 23 network names, one frame rule.
Not all of them alert. Home and fixed security cameras, vehicle routers and some others are only marked in the lists:
[which do what](docs/DETECTION_COVERAGE.md).

- Plate readers and their battery packs.
- Dash, body and action cameras.
- Trackers that stay near you.
- Drones, and the place they give up: the pilot, the take-off spot or a fixed point. [What a drone's page has](docs/DETECTION_COVERAGE.md#a-drones-page).
- Gear from makers of police radar, lightbars and gunshot sensors, and police and trade radios. It knows them by their Wi-Fi or Bluetooth: it is
  not a radar detector.
- Camera glasses, hidden cameras by the Wi-Fi name they come with, hacker tools, vehicle routers, adult toys.
- Three things told from the air itself, not from the list: a Pwnagotchi (a pocket gadget that captures Wi-Fi handshakes), a run of disconnect frames
  aimed at one network, an open network wearing a locked one's name.
- With an [ESP32-S31-Zero node](docs/ZERO_NODE.md): Bluetooth Classic, and in it the kind of serial radio found in fuel-pump card skimmers. SKIMMER? is a
  question, not proof.

Switch any family off.

<a id="on-the-handheld"></a>

## What it does

On both handhelds, except where a line says otherwise.

<p align="center">
<img src="docs/releases/v0.3.0/find.png" width="19%" alt="FIND: one device's signal, and the way to turn after one turn with a directional antenna">
<img src="docs/releases/v0.3.0/radar.png" width="19%" alt="RADAR: every device on one scope">
<img src="docs/releases/v0.3.0/spectrum.png" width="19%" alt="SPECTRUM: a Wi-Fi band as the radio hears it">
<img src="docs/releases/v0.10.0/drive-map.png" width="19%" alt="DRIVE on a map: a recording under way, and an arrow where you are">
<img src="docs/releases/v0.10.0/mapped-alpr.png" width="19%" alt="MAPPED ALPR, AHEAD: told before a plate reader that is on the map">
</p>
<p align="center"><sub>FIND, RADAR, SPECTRUM, DRIVE, and DRIVE before a mapped plate reader (a made-up town), on the 3.5" handheld. FIND is shown after a turn with a directional
antenna. The drive is made up; the map is downtown Chicago, © <a href="https://www.openstreetmap.org/copyright">OpenStreetMap</a> contributors.</sub></p>

**Alerts**

- **It explains itself.** Each alert is HIGH, MED or LOW and says what it is, what matched and which radio heard it.
- **ACK** takes one off HOME; ALERTS still lists it. **MINE** marks a device as yours: it stops raising alerts.
- **ALERT BEEP** says it out loud. Switch it off in SETTINGS, SOUND.
- **Your own watch names,** in a small text file on the card. [How](docs/WATCH_NAMES.md).
- **EARLIER.** An alert's DETAILS says on how many earlier drives the same thing was told, and when last.
  [What it keeps, and how to wipe it](docs/DETECTION_COVERAGE.md#heard-on-earlier-drives).

**Looking around**

- **FIND.** Follow one device by its signal while you walk. On the 3.5" handheld, fit a directional antenna, turn once on the spot, and a mark shows
  its best guess at the direction. A Bluetooth Classic device is followed through an [ESP32-S31-Zero node](docs/ZERO_NODE.md) you carry, a reading about every twelve seconds.
- **RADAR.** Up to 512 devices on one scope, the louder the nearer the middle. It shows how near, not which way; the 3.5" handheld can
  estimate the way after a slow turn with a directional antenna.
- **SPECTRUM.** A Wi-Fi band drawn from the radio's own samples. On the 4.3" handheld 5 GHz needs nodes.
- **Lists.** WI-FI, BLE, CLIENTS, PROBES, CHANNELS, and a device's signal HISTORY.
- **GLOSSARY.** What each thing is, who makes it, and why you would want to know.

**Driving** (the 4.3" handheld needs your position from a 3.5" one for REC, MAP and mapped cameras)

- **REC** writes the drive to the card, GPS track and all, in the format of WiGLE, a public map of wireless networks. POI saves the spot
  in the recording. AUTO REC starts by itself at the first GPS fix; off until you ask.
- **MAP.** DRIVE shows your drive on a map file from the card: no phone, no internet. + and - zoom, and a finger moves it. An arrow is you moving, a dot is
  you stopped, a flag is the end of a finished drive. With no map, DRIVE shows the channels. [Make your map](docs/MAPS.md).
- **Mapped cameras.** About ten seconds before one that is on your map, an outlined bar says so. Two falling notes for a plate
  reader, one short note for a police or city camera. No mark, or no word, does not mean no camera. [What each mark means](docs/MAPS.md#cameras-on-the-map).
- **Wardrive with your phone.** Either handheld streams the Wi-Fi networks and Bluetooth devices it hears to WarDriveGo or Biscuit. It needs no GPS and no card for this: the phone adds the place.
  With an [ESP32-S31-Zero node](docs/ZERO_NODE.md), Bluetooth Classic devices go too.
  [Turn it on](#wardrive-with-your-phone).
- **Uploads.** Sends your drives to WiGLE, WarDrift and WDG Wars, sites that collect them. [Over your own Wi-Fi, only when you say](docs/UPLOADS.md).
- **SCAN PLAN.** BALANCE, EVEN, LINGER, or CUSTOM, where you choose how often each group of channels is visited.
- **CAPTURE** writes a file for Wireshark; off until you ask. The 4.3" handheld captures channel 1 only.

<a id="wardrive-with-your-phone"></a>

**To wardrive with your phone,** on either handheld:

1. SETTINGS, NODES + PHONE, FLEET, **BRIDGES**.
2. Pick **WARDRIVE GO** or **BISCUIT**. The row says WAITING.
3. Open the app on your phone and connect to Lookout. The row says SENDING NETWORKS.

**Looking after itself**

- **BOARD UPDATE,** without a cable, from the card or over your own Wi-Fi. [More](#updating-the-handheld).
- **CHARGE MODE.** Hold BOOT for three seconds: radios off, screen dark, only charging. A tap shows the battery.
- Colour themes, a time zone for the clock, portrait and landscape.

## If you add boards

Neither handheld needs these. They help it hear more.

| Board | What it adds |
| --- | --- |
| Seeed XIAO ESP32-C5 or LilyGO T-Dongle C5, as **radio nodes** | They share out the Wi-Fi channels, 2.4 and 5 GHz, and can listen for Bluetooth. Your handheld updates them by radio |
| [Waveshare ESP32-S31-Zero](https://www.waveshare.com/esp32-s31-zero.htm), as a **node** | Bluetooth Classic. It calls out to hear it: [what it is and what it sends](docs/ZERO_NODE.md) |
| **The other handheld** | Together, the 4.3" one runs the nodes and is the big screen, and the 3.5" one gives it your position and 5 GHz: [how to set them up](docs/BOARD_43.md#set-it-up) |

**Pair them.** One secret key for your set: your boards then talk encrypted and take no orders from anybody else's. The key goes in by cable.
A board without it says NOT PAIRED. [How to pair](docs/PAIR_YOUR_BOARDS.md).

A node only listens until its handheld says otherwise. It does call out for one by radio whenever it has power. The 4.3" handheld answers nodes from its first
start, because NODES is on there when it is new; you can switch it off. [What Lookout sends](DISCLAIMER.md#what-it-sends).

<p align="center"><img src="docs/releases/v0.10.0/board-sheet.png" width="62%" alt="The 4.3&quot; handheld with nodes and a 3.5&quot; handheld beside it: HOME, DRIVE on a map, NODES and RADAR"></p>

<p align="center"><sub>The 4.3" handheld with twelve nodes and a 3.5" handheld beside it. Desk drawings: the devices and the drive are made up. The map is
downtown Chicago, © <a href="https://www.openstreetmap.org/copyright">OpenStreetMap</a> contributors.</sub></p>

## The flasher

Nothing to install: **[slickrick773.github.io/lookout](https://slickrick773.github.io/lookout/)**

Open it in desktop Chrome or Edge, plug the board in, pick its pack, connect, type the end of the address it shows, tick which board it is, write. It
flashes both handhelds and the nodes. Before it writes, it sends a file with the board's saved settings to your downloads
folder: keep that to yourself.

If a board does not answer, put it in download mode by hand: hold BOOT, tap RST, release BOOT, then connect.

<details>
<summary><b>What the flasher does, step by step</b></summary>

- **Reads first.** Connect and it shows the chip and the end of the board's address. Reading changes nothing on
  the board.
- **Asks before it writes.** Type the last three bytes of the address it shows. It reads the address again just
  before it writes and stops if it changed.
- **Saves first.** It reads the first 64 KB of the board and sends it to your downloads folder before anything is
  written. The page cannot see whether your browser kept it. That file holds the board's saved settings: keep it
  to yourself.
- **Checks its work.** The bootloader, the table and the program are each read back and compared. Saved settings
  are not written over.
- **Five packs.** 3.5" handheld, XIAO node, T-Dongle node, ESP32-S31-Zero node, 4.3" handheld.
- **Pairs your boards.** Step 4: one press hands the key to every board plugged in.
- **RESTORE.** Puts a saved file back on the board it came from: bootloader, table, start-up choice and saved
  settings.
- **Stays with you.** Nothing read from a board leaves your browser.

</details>

**Files for the card** (optional): the makers' names (`vendors.bin`) and the nodes' update files. Without the names, VENDOR shows UNKNOWN, and scans and alerts
still work. Unzip the release's `lookout-VERSION-card.zip` on the computer and copy the files inside its folder, not the folder, to the card's top folder.
For the 3.5" handheld the flasher can do it through the cable: step 3 on the page. [Make the names file yourself](docs/VENDOR_NAMES.md).

<a id="updating-the-handheld"></a>

### Updating your handheld

SETTINGS, NODES + PHONE, BOARD UPDATE, on the 3.5" handheld from v0.6.0 and the 4.3" one from v0.4.0. An older one needs the flasher once.

- **CHECK ONLINE** asks this project's latest release, over the Wi-Fi in your [keys file](docs/UPLOADS.md), a small text file on the card. The 4.3" handheld joins 2.4 GHz networks only.
- **CHECK CARD** looks in the card's top folder for two files from [the release](../../releases/latest): `lookout_board_2.bin` and `lookout_board_2.upd` for the 3.5" handheld,
  `lookout_board_1.bin` and `lookout_board_1.upd` for the 4.3" one.

Only an image signed with Lookout's key is taken. The new one starts on trial: if it does not run well, the old one comes back.

### Offline

The same page is in `lookout-VERSION-installer.zip` from [the release](../../releases/latest): unzip it, run
`python3 -m http.server 8765 --bind 127.0.0.1` in that folder and open `http://127.0.0.1:8765`. Opening `index.html`
straight from the folder does not work.

Built on the [ESP32-C5-BSP](https://github.com/slickrick773/ESP32-C5-BSP) web doctor and Espressif's esptool-js.

<details>
<summary><b>What each file in the release is</b></summary>

| File | What |
| --- | --- |
| `lookout-VERSION-installer.zip` | The flasher and its images, to run offline |
| `lookout-VERSION-card.zip` | What goes in a card's top folder: the makers' names and the signed node images |
| `lookout-VERSION-nodes.bin` | The node images as the 3.5" handheld's own flash carries them |
| `lookout_board_1.bin` `lookout_board_1.upd` | The 4.3" handheld's own update and its signed description, for its card or for CHECK ONLINE |
| `lookout_board_2.bin` `lookout_board_2.upd` | The 3.5" handheld's, the same |
| `lookout-VERSION-papers.zip` | The disclaimer, the credits and the licences' texts |
| `lookout-VERSION-handheld-relink.zip` `lookout-VERSION-node-xiao-relink.zip` `lookout-VERSION-node-tdongle-relink.zip` | Each image's compiled parts, the source of the Arduino core and its libraries, and the script that links them again |
| `SHA256SUMS.txt` | Checksums of all of the above |

</details>

## How it was checked

- **At the desk.** About 170 test programs run on macOS and Ubuntu at every change published here.
- **On the air.** [Skinwalker](https://github.com/slickrick773/skinwalker) sent 307 of the 314 rules the list held at v0.1.0, and Lookout matched
  them. PWNAGOTCHI has been sent and told since. That proves the rule, not that every real device sends the sign.
- **On the road, the 3.5" handheld.** Twelve nodes and a phone, twenty minutes: 14,934 networks and 8,259 Bluetooth addresses. The phone's own log held
  all but two of those networks.
- **On the road, the 4.3" handheld.** Twenty-five nodes, six hours in one recording: 58,747 networks and 37,922 Bluetooth addresses, with no card
  error, no restart and no lost row.
- **Card out, card back.** The 3.5" handheld's card was pulled on a drive with the map up and put back: the map came back by itself.
- **Updates without a cable.** The 4.3" handheld updated twelve nodes over the air in one run. The 3.5" handheld downloaded a new release over Wi-Fi,
  installed it and restarted on it.

## Its other half

<p align="center"><img src="media/skinwalker-boot.png" width="240" alt="Skinwalker's boot screen"></p>

[Skinwalker](https://github.com/slickrick773/skinwalker) is the test transmitter built against Lookout. It wears the signals Lookout is meant to catch, so the
watch list gets proven on the air and not on paper.

## Build it

The source is all here, the kit it is built on included (`kit/`). You need [PlatformIO](https://platformio.org) and,
for the desk tests, Make, a C++17 compiler, Python 3, Node, OpenSSL and zlib's headers (`zlib1g-dev` on Ubuntu).
The desk tests run with GCC on Linux and Apple Clang on macOS. Clang treats warnings as errors.
GCC reports warnings and keeps building. Use `make test STRICT=1` to treat warnings as errors with either compiler.

```sh
make test                                        # desk tests, no board needed
pio run -d firmware/ws_c5_35 -e lookout          # the 3.5" handheld
pio run -d firmware/xiao_c5_node -e node         # a node on a XIAO ESP32-C5
pio run -d firmware/xiao_c5_node -e node_tdongle # a node on a T-Dongle-C5
idf.py --preview -C firmware/s31_43c_manager -B $PWD/build/s31_43c build  # the 4.3" handheld: ESP-IDF 6.1
idf.py --preview -C firmware/s31_zero_node -B $PWD/build/s31_zero_node build  # the ESP32-S31-Zero node: ESP-IDF 6.1
```

| Path | What |
| --- | --- |
| `src/` | The pages and the detector, with no board in them |
| `firmware/` | The board builds: the 3.5" handheld, the nodes and the 4.3" handheld |
| `kit/` | Skateboard: screens, tables, matching and the radio code for the chip |
| `tests/` | Desk tests |
| `web/` | The flasher page and the map maker page |
| `tools/` | Scripts for a computer: maps, camera marks, makers' names, pairing |
| `docs/` | What each part does |

## Coming next

- Lookout on Waveshare's 2.8" ESP32-C5 board.
- A GPS for the 4.3" handheld, so it records and maps on its own.

Plans change. Want something else, or to help with one of these? [Open an issue](../../issues).

## Send a change

Pull requests are welcome, and most of the code runs without a board: [how to send one](CONTRIBUTING.md). Found a security hole? [Report it
privately](SECURITY.md).

## Disclaimer and licences

Lookout is free software under the [GNU General Public License, version 3](LICENSE), with no warranty. Copyright
(C) 2026 slickrick773. That covers everything here that is not someone else's, the kit in `kit/` included.

Additional permission under GNU GPL version 3 section 7: if you modify Lookout, or any covered work, by linking or
combining it with the libraries Espressif Systems publishes only in compiled form (the Wi-Fi, Bluetooth and radio
libraries of ESP-IDF and of the Arduino core for ESP32), the licensors of Lookout grant you additional permission to
convey the resulting work. Corresponding Source for a non-source form of such a combination shall include the source
code of the parts of Lookout used, and need not include the source code of those libraries.

Read [the disclaimer](DISCLAIMER.md) before using it. What is in the firmware, whose it is and under which licence
is in [CREDITS.md](CREDITS.md); the licences' texts are in [licenses/](licenses/).
