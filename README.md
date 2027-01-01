# Lookout

They have been watching you for years. Lookout watches back.

A handheld that listens to Wi-Fi (2.4 and 5 GHz) and Bluetooth and tells you when a plate reader, camera, tracker or drone it knows is near.
It says what matched and why. A match is a reason to look, not proof.

**Two ways it finds a camera:**

- **It hears it:** the camera's Wi-Fi or Bluetooth, when you are near.
- **It is on your map:** with a GPS and [a file you make](docs/MAPS.md), it warns you before a plate reader, police camera or city camera that volunteers
  have mapped, even one that sends nothing.

A silent camera that nobody has mapped gets past both, so no alert does not mean that nothing is there.

**[Flash it from a computer](https://slickrick773.github.io/lookout/)** (desktop Chrome or Edge, not a phone) · [All files of v0.10.0](../../releases/latest) (to start you do not need them) · [Release notes](docs/releases/v0.10.0.md) · [Watch the film](https://slickrick773.github.io/lookout/film/lookout-0.3.0-portrait.mp4) (51 s, no sound)

<p align="center">
<img src="docs/releases/v0.3.0/home.png" width="30%" alt="Home: a plate reader heard nearby, and what else is around">
<img src="docs/releases/v0.3.0/alert.png" width="30%" alt="The alert: a plate reader, how strong, and that its maker's address gave it away">
</p>
<p align="center"><sub>Drawn from the real pages, with made-up devices.</sub></p>

## Start here

Lookout runs on two handhelds, and either works alone. These steps are for the **3.5" handheld**: 2.4 and 5 GHz, and it takes a GPS. The **4.3" handheld**
has a bigger screen. [Alone it gives 2.4 GHz and Bluetooth alerts](docs/BOARD_43.md#what-it-needs), and streams to your phone. 5 GHz comes from nodes, and your
place, for its own recordings and map, from a 3.5" one.

1. **Get the board:** [Waveshare ESP32-C5-Touch-LCD-3.5](https://www.waveshare.com/esp32-c5-touch-lcd-3.5.htm). It is all you need to scan and get alerts.
2. **Flash it:** plug it into a computer, open the [flasher](https://slickrick773.github.io/lookout/), pick the 3.5" handheld and follow the steps.
3. **Press RST.** It starts listening. Scanning is passive by default.

**To record your drives** add both: a microSD card formatted FAT32 (cards over 32 GB usually come as exFAT, which it cannot read), and a
[Waveshare LC76G GPS](https://www.waveshare.com/lc76g-gnss-module.htm) on the board's I2C header: four wires,
VCC to 3V3, GND to GND, SDA to SDA and SCL to SCL.
Without a GPS fix no network is written, because a row needs a place and a time.

**To see a map, and be told before you pass a mapped camera,** you need those two and the map files. You make them once, free,
on a web page: [the map maker](https://slickrick773.github.io/lookout/maps/), in Chrome or Edge on a computer. [How](docs/MAPS.md).

Everything else is optional: a battery, [a printed case](https://github.com/slickrick773/waveshare-c5-35-battery-case)
([MakerWorld](https://makerworld.com/en/models/3871491-battery-case-for-waveshare-esp32-c5-touch-lcd-3-5)), and [more boards](#if-you-add-boards).

**Stuck?** [Open an issue](../../issues) and say which board, which version (SETTINGS, ABOUT) and what the screen says.

**Which battery.** Lookout charges it at 200 mA, so it must be one whose maker allows 200 mA or more: look for the charge current on the
battery or its data sheet. If yours is 3,000 mAh or more and its maker allows 400 mA, SETTINGS, BATTERY, SIZE has LARGE, which charges at 400 mA.
Never pick LARGE for a smaller one: it can overheat. The board cannot tell which battery it has, so go back to SMALL before you fit a smaller one.
([More](docs/SETTINGS.md#battery-on-the-handheld))

## Why Lookout

- **It explains itself.** Every alert says what it is, what matched and which radio heard it.
- **It helps you find the thing.** FIND follows one device by its signal while you walk.
- **It shows everything at once.** RADAR puts up to 512 devices on one scope, the louder the nearer the middle.
- **It maps your drive.** No phone, no internet: the map is a file on its card.
- **It updates without a cable.** You press a button. It takes signed images only, from its card or over your own Wi-Fi. If a new one does not run well, the old one comes back.
- **It grows if you want it to.** Add radio nodes to hear more, and lock the link between your boards with your own key.

## What it looks for

367 entries on [the watch list](docs/DETECTION_COVERAGE.md): 259 makers' address blocks, 87 Bluetooth signs, 20 network names, one frame rule.
Not all of them alert. Home and fixed security cameras, vehicle routers and some others are only marked in the lists:
[which do what](docs/DETECTION_COVERAGE.md).

- Plate readers and their battery packs.
- Dash, body and action cameras.
- Trackers that stay near you.
- Drones, and the place they give up: the pilot, the take-off spot or a fixed point. [What a drone's page has](docs/DETECTION_COVERAGE.md#a-drones-page).
- Gear from makers of police radar, lightbars and gunshot sensors, and police and trade radios. It knows them by their Wi-Fi or Bluetooth: it is
  not a radar detector.
- Camera glasses, hacker tools, vehicle routers, adult toys.
- Three things told from the air itself, not from the list: a Pwnagotchi (a pocket gadget that captures Wi-Fi handshakes), a run of disconnect frames
  aimed at one network, an open network wearing a locked one's name.
- With an [ESP32-S31-Zero node](docs/ZERO_NODE.md): Bluetooth Classic, and in it the kind of serial radio found in fuel-pump card skimmers. SKIMMER? is a
  question, not proof.

Switch any family off.

<a id="on-the-handheld"></a>

## On the 3.5" handheld

<p align="center">
<img src="docs/releases/v0.3.0/find.png" width="30%" alt="FIND: one device's signal, and the way to turn after one turn with a directional antenna">
<img src="docs/releases/v0.3.0/radar.png" width="30%" alt="RADAR: every device on one scope">
</p>
<p align="center">
<img src="docs/releases/v0.3.0/spectrum.png" width="30%" alt="SPECTRUM: a Wi-Fi band as the radio hears it">
<img src="docs/releases/v0.10.0/drive-map.png" width="30%" alt="DRIVE on a map: a recording under way, and an arrow where you are">
<img src="docs/releases/v0.10.0/mapped-alpr.png" width="30%" alt="MAPPED ALPR, AHEAD: told before a plate reader that is on the map">
</p>
<p align="center"><sub>FIND, RADAR, SPECTRUM, DRIVE, and DRIVE before a mapped plate reader (a made-up town). FIND is shown after a turn with a directional antenna, DRIVE with a map on the card.
The drive is made up; the map is downtown Chicago, © <a href="https://www.openstreetmap.org/copyright">OpenStreetMap</a> contributors.</sub></p>

**Alerts**

- HIGH, MED or LOW, alerts first and the rest under them. ACK takes one off HOME; ALERTS still lists it, marked SEEN.
- **ALERT BEEP** says it out loud. Switch it off in SETTINGS, SOUND.
- **MINE** marks a device as yours: it stops raising alerts.
- **Your own watch names.** Write names to watch for in a small text file on the card, and Lookout alerts on those too. [How](docs/WATCH_NAMES.md).
- **EARLIER.** An alert's DETAILS says on how many earlier drives the same thing was told, and when last.
  [What it keeps, and how to wipe it](docs/DETECTION_COVERAGE.md#heard-on-earlier-drives).

**Looking around**

- **FIND.** Hunt one device by signal. Fit a directional antenna, turn once on the spot, and a mark shows its best guess at the bearing.
- **RADAR.** Wi-Fi squares, Bluetooth diamonds, alerts big and in their colour. Standing still it is range only, and says so. Turn once, slowly,
  with a directional antenna, and what it heard clearly all the way round moves to its estimated bearing. Filter by kind or by range; no
  filter hides an alert.
- **SPECTRUM.** Both Wi-Fi bands, drawn from the radio's own samples.
- **Lists.** WI-FI, BLE, CLIENTS, PROBES, CHANNELS, and a device's signal HISTORY.
- **GLOSSARY.** TERMS, GEAR, MAKERS, LORE. What each thing is, who makes it, and why you would want to know.

**Recording**

- **REC** writes the drive to the card, GPS track and all, in the format of WiGLE, a public map of wireless networks. POI saves the spot
  in the recording; the map does not show it. A saved
  drive opens on its numbers and its track, over the map if the card has one there.
- **MAP.** With a map file on the card, DRIVE shows your drive on it as you go, with you in the middle. + and - zoom, and a finger moves it. An arrow is you moving, a dot is
  you stopped, a flag is the end of a finished drive. [Make your map](docs/MAPS.md).
- **Mapped cameras.** The map maker also makes a file of the plate readers, police cameras and city cameras OpenStreetMap volunteers have
  mapped. The map marks them, and about ten seconds before one, while you have a GPS fix, an outlined bar says so: from the map, not heard. Two falling notes for a plate
  reader, one short note for a police or city camera. No mark, or no word, does not mean no camera. [What each mark means](docs/MAPS.md#cameras-on-the-map).
- **AUTO REC** starts by itself at the first GPS fix. Off until you ask.
- **CAPTURE** writes a file for Wireshark. Off until you ask.
- **Uploads.** Sends your drives to WiGLE, WarDrift and WDG Wars, sites that collect them. [Over your own Wi-Fi, only when you say](docs/UPLOADS.md).
- **Phone.** Streams what it hears over Bluetooth to a phone app: WarDriveGo or Biscuit. The handheld needs no GPS for this: the phone adds the place.
- **SCAN PLAN.** BALANCE, EVEN, LINGER, or CUSTOM, where you choose how often each group of channels is visited.

**Looking after itself**

- **BOARD UPDATE.** SETTINGS, NODES + PHONE. From the card, or this project's latest release over your own Wi-Fi. [More](#updating-the-handheld).
- **CHARGE MODE.** Hold BOOT for three seconds: radios off, screen dark, only charging. A tap shows the battery.
- Nine colour themes, a time zone for the clock, portrait and landscape.

## If you add boards

The 3.5" handheld needs none of these.

| Board | What it adds |
| --- | --- |
| Seeed XIAO ESP32-C5 or LilyGO T-Dongle C5, as **radio nodes** | They share out the Wi-Fi channels and can listen for Bluetooth, so the 3.5" handheld hears more. It updates them by radio |
| [Waveshare ESP32-S31-Zero](https://www.waveshare.com/esp32-s31-zero.htm), as a **node** | Bluetooth Classic, which the 3.5" handheld's own radio cannot hear. It calls out to do it: [what it is and what it sends](docs/ZERO_NODE.md) |
| [Waveshare ESP32-S31-Touch-LCD-4.3C](https://www.waveshare.com/esp32-s31-touch-lcd-4.3c.htm), the **4.3" handheld** | A bigger screen. It runs the nodes and shows the same pages, the map and the mapped camera warnings included, with room to read them. Alone it does 2.4 GHz and Bluetooth, and streams to your phone. 5 GHz comes from nodes, and its place from a 3.5" handheld, as it has no GPS: [how to set it up](docs/BOARD_43.md) |

**Pair them.** One secret key for your set: your boards then talk encrypted and take no orders from anybody else's. The key goes in by cable.
A board without it says NOT PAIRED. [How to pair](docs/PAIR_YOUR_BOARDS.md).

A node only listens until its handheld says otherwise. It does call out for one by radio whenever it has power. [What Lookout sends](DISCLAIMER.md#what-it-sends).

<p align="center"><img src="docs/releases/v0.10.0/board-sheet.png" width="62%" alt="The optional 4.3&quot; board: HOME, DRIVE on a map, NODES and RADAR"></p>

<p align="center"><sub>The optional 4.3" handheld. Desk drawings: the devices and the drive are made up. The map is
downtown Chicago, © <a href="https://www.openstreetmap.org/copyright">OpenStreetMap</a> contributors.</sub></p>

## The flasher

Nothing to install: **[slickrick773.github.io/lookout](https://slickrick773.github.io/lookout/)**

Open it in desktop Chrome or Edge, plug the board in, pick its pack, connect, type the end of the address it shows, tick which board it is, write. It
flashes the 3.5" handheld, the radio nodes and the 4.3" handheld over USB. Before it writes, it sends a file with the board's saved settings to your downloads
folder: keep that to yourself.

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

When it says done, press RST on the board once. If the board does not answer, put it in download mode by hand: hold BOOT, tap RST, release BOOT, then connect.

A 3.5" handheld's SD card takes a few files from the release: the vendor names (`vendors.bin`) and the radio nodes' update files. The flasher can put them on the card through the cable: step 3 on the page, with the 3.5" handheld running Lookout and its card in. A card reader works too: unzip the release's card pack (`lookout-VERSION-card.zip`) on the computer and copy the files inside its folder, not the folder, to the card's top folder. Without the names, VENDOR shows UNKNOWN and scans and alerts still work. To make the names file yourself, see [Vendor names from the card](docs/VENDOR_NAMES.md).

<a id="updating-the-handheld"></a>

### Updating the 3.5" handheld

From v0.6.0 on, the 3.5" handheld can update itself: SETTINGS, NODES + PHONE, BOARD UPDATE. An older one needs the flasher once.
CHECK CARD looks for `lookout_board_2.upd` and `lookout_board_2.bin`, both from [the release](../../releases/latest), in the card's top folder.
CHECK ONLINE asks this project's latest release, over the Wi-Fi in your [keys file](docs/UPLOADS.md), a small text file on the card. It restarts to look, and scans nothing meanwhile. Only an image signed with Lookout's key is taken. The new
one starts on trial: if it does not run well for a minute, the old one comes back. The flasher is still the way to change the node images the 3.5" handheld carries.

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
| `web/flasher/` | The flasher page |
| `tools/` | Scripts for a computer: maps, camera marks, makers' names, pairing |
| `docs/` | What each part does |

## Coming next

- Bluetooth Classic devices in recordings and in FIND, with an ESP32-S31-Zero node.
- Lookout on Waveshare's 2.8" ESP32-C5 board.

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
