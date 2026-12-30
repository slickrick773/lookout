# Lookout

They have been watching you for years. Lookout watches back.

A handheld that listens to Wi-Fi (2.4 and 5 GHz) and Bluetooth and tells you when a plate reader, camera, tracker or drone it knows is near.
It says what matched and why. A match is a reason to look, not proof.

**[Flash it from a computer](https://slickrick773.github.io/lookout/)** (desktop Chrome or Edge, not a phone) · [Get v0.7.0](../../releases/latest) · [Release notes](docs/releases/v0.7.0.md) · [Watch the film](https://slickrick773.github.io/lookout/film/lookout-0.3.0-portrait.mp4) (51 s, no sound)

<p align="center">
<img src="docs/releases/v0.3.0/home.png" width="45%" alt="Home: a plate reader heard nearby, and what else is around">
<img src="docs/releases/v0.3.0/alert.png" width="45%" alt="The alert: a plate reader, how strong, and that its maker's address gave it away">
</p>
<p align="center"><sub>Drawn from the real pages, with made-up devices.</sub></p>

## Start here

1. **Get the board:** [Waveshare ESP32-C5-Touch-LCD-3.5](https://www.waveshare.com/esp32-c5-touch-lcd-3.5.htm). It is all you need to scan and get alerts.
2. **Flash it:** plug it into a computer, open the [flasher](https://slickrick773.github.io/lookout/), pick the handheld and follow the steps.
3. **Press RST.** It starts listening. Scanning is passive by default.

**To record your drives** add both: a microSD card, and a [Waveshare LC76G GPS](https://www.waveshare.com/lc76g-gnss-module.htm) on the board's I2C header.
Without a GPS fix no network is written, because a row needs a place and a time.

Everything else is optional: a battery, [a printed case](https://github.com/slickrick773/waveshare-c5-35-battery-case)
([MakerWorld](https://makerworld.com/en/models/3871491-battery-case-for-waveshare-esp32-c5-touch-lcd-3-5)), and [more boards](#if-you-add-boards).

## Why Lookout

- **It explains itself.** Every alert says what it is, what matched and which radio heard it.
- **It helps you find the thing.** FIND follows one device by its signal while you walk.
- **It shows everything at once.** RADAR puts up to 512 devices on one scope, the louder the nearer the middle.
- **It updates itself.** From its card or over your own Wi-Fi, signed images only. If a new one does not run well, the old one comes back.
- **It grows if you want it to.** Add radio nodes to hear more, and lock the link between your boards with your own key.

## What it looks for

315 entries on [the watch list](docs/DETECTION_COVERAGE.md): 210 makers' address blocks, 84 Bluetooth signs, 20 network names, one frame rule.

- Plate readers and their battery packs.
- Dash, body and action cameras.
- Trackers that stay near you.
- Drones, and the place they give up: the pilot, the take-off spot or a fixed point.
- Camera glasses, hacker tools, vehicle routers, adult toys.
- Three things told from the air itself, not from the list: a Pwnagotchi's beacon, a run of disconnect frames
  aimed at one network, an open network wearing a locked one's name.
- With an [ESP32-S31-Zero node](docs/ZERO_NODE.md): Bluetooth Classic, and in it the kind of serial radio found in fuel-pump card skimmers. SKIMMER? is a
  question, not proof.

Switch any family off.

## On the handheld

<p align="center">
<img src="docs/releases/v0.3.0/find.png" width="45%" alt="FIND: one device's signal, and the way to turn after one turn with a directional antenna">
<img src="docs/releases/v0.3.0/radar.png" width="45%" alt="RADAR: every device on one scope">
</p>
<p align="center">
<img src="docs/releases/v0.3.0/spectrum.png" width="45%" alt="SPECTRUM: a Wi-Fi band as the radio hears it">
<img src="docs/releases/v0.3.0/drive-live.png" width="45%" alt="DRIVE: a recording under way">
</p>
<p align="center"><sub>FIND, RADAR, SPECTRUM and DRIVE. FIND is shown after a turn with a directional antenna.</sub></p>

**Alerts**

- HIGH, MED or LOW, alerts first and the rest under them. ACK clears one from the page; the list remembers.
- **ALERT BEEP** says it out loud. Switch it off in SETTINGS, SOUND.
- **MINE** marks a device as yours: it stops raising alerts.

**Looking around**

- **FIND.** Hunt one device by signal. Fit a directional antenna, turn once on the spot, and a mark shows its best guess at the bearing.
- **RADAR.** Wi-Fi squares, Bluetooth diamonds, alerts big and in their colour. Standing still it is range only, and says so. Turn once, slowly,
  with a directional antenna, and what it heard clearly all the way round moves to its estimated bearing. Filter by kind or by range; no
  filter hides an alert.
- **SPECTRUM.** Both Wi-Fi bands, drawn from the radio's own samples.
- **Lists.** WI-FI, BLE, CLIENTS, PROBES, CHANNELS, and a device's signal HISTORY.
- **GLOSSARY.** TERMS, GEAR, MAKERS, LORE. What each thing is, who makes it, and why you would want to know.

**Recording**

- **REC** writes the drive to the card in WiGLE's format, GPS track and all. POI marks a spot. A saved drive opens on its numbers and its
  track. There is no map on the handheld.
- **AUTO REC** starts by itself at the first GPS fix. Off until you ask.
- **CAPTURE** writes a file for Wireshark. Off until you ask.
- **Uploads.** WiGLE, WarDrift, WDG Wars. [Over your own Wi-Fi, only when you say](docs/UPLOADS.md).
- **Phone.** Shows up to WarDriveGo or Biscuit over Bluetooth and streams what it hears.
- **SCAN PLAN.** BALANCE, EVEN, LINGER, or CUSTOM, where you choose how often each group of channels is visited.

**Looking after itself**

- **BOARD UPDATE.** SETTINGS, NODES + PHONE. From the card, or this project's latest release over your own Wi-Fi. [More](#updating-the-handheld).
- **CHARGE MODE.** Hold BOOT for three seconds: radios off, screen dark, only charging. A tap shows the battery.
- Nine colour themes, a time zone for the clock, portrait and landscape.

## If you add boards

The handheld needs none of these.

| Board | What it adds |
| --- | --- |
| Seeed XIAO ESP32-C5 or LilyGO T-Dongle C5, as **radio nodes** | They share out the Wi-Fi channels and can listen for Bluetooth, so the handheld hears more. It updates them by radio |
| [Waveshare ESP32-S31-Zero](https://www.waveshare.com/esp32-s31-zero.htm), as a **node** | Bluetooth Classic, which the handheld's own radio cannot hear. It calls out to do it: [what it is and what it sends](docs/ZERO_NODE.md) |
| [Waveshare ESP32-S31-Touch-LCD-4.3C](https://www.waveshare.com/esp32-s31-touch-lcd-4.3c.htm), a **bigger screen** | Runs the nodes, shows the same pages with room to read them, draws your drive on a map. It has no GPS and no 5 GHz of its own, so it works beside a handheld and does not replace one: [how to set it up](docs/BOARD_43.md) |

**Pair them.** One secret key for your set: your boards then talk encrypted and take no orders from anybody else's. The key goes in by cable.
A board without it says NOT PAIRED. [How to pair](docs/PAIR_YOUR_BOARDS.md).

A node only listens until its handheld says otherwise. It does call out for a handheld by radio whenever it has power. [What Lookout sends](DISCLAIMER.md#what-it-sends).

![The optional 4.3" board: HOME, DRIVE on a map, NODES and RADAR](docs/releases/v0.6.1/board-sheet.png)

<p align="center"><sub>The optional 4.3" board. The map is on this board only, not on the handheld. Desk drawings: the devices and the drive are made up. The map is
downtown Chicago, © <a href="https://www.openstreetmap.org/copyright">OpenStreetMap</a> contributors.</sub></p>

## The flasher

One click, nothing to install: **[slickrick773.github.io/lookout](https://slickrick773.github.io/lookout/)**

Open it in desktop Chrome or Edge, plug the board in, write. It flashes the handheld, the radio nodes and the 4.3"
board over USB, through the chip's own loader.

- **Reads first.** Connect and it shows the chip and the end of the board's address. Reading changes nothing on
  the board.
- **Asks before it writes.** Type the last three bytes of the address it shows. It reads the address again just
  before it writes and stops if it changed.
- **Saves first.** It reads the first 64 KB of the board and sends it to your downloads folder before anything is
  written. The page cannot see whether your browser kept it. That file holds the board's saved settings: keep it
  to yourself.
- **Checks its work.** The bootloader, the table and the program are each read back and compared. Saved settings
  are not written over.
- **Five packs.** Handheld, XIAO node, T-Dongle node, ESP32-S31-Zero node, 4.3" board.
- **Pairs your boards.** Step 4: one press hands the key to every board plugged in.
- **RESTORE.** Puts a saved file back on the board it came from: bootloader, table, start-up choice and saved
  settings.
- **Stays with you.** Nothing read from a board leaves your browser.

When it says done, press RST on the board once. If the board does not answer, put it in download mode by hand: hold BOOT, tap RST, release BOOT, then connect.

A handheld's SD card takes a few files from the release: the vendor names (`vendors.bin`) and the radio nodes' update files. The flasher can put them on the card through the cable: step 3 on the page, with the handheld running Lookout and its card in. A card reader works too: unzip the release's card pack (`lookout-VERSION-card.zip`) on the computer and copy the files inside its folder, not the folder, to the card's top folder. Without the names, VENDOR shows UNKNOWN and scans and alerts still work. To make the names file yourself, see [Vendor names from the card](docs/VENDOR_NAMES.md).

### Updating the handheld

After that, the handheld can update itself. SETTINGS, NODES + PHONE, BOARD UPDATE. CHECK CARD looks for `lookout_board_2.upd` and
`lookout_board_2.bin` in the card's top folder; CHECK ONLINE asks this project's latest release, over the Wi-Fi in your
[keys file](docs/UPLOADS.md). It restarts to look, and scans nothing meanwhile. Only an image signed with Lookout's key is taken. The new
one starts on trial: if it does not run well for a minute, the old one comes back. The flasher is still the way to change the node images the handheld carries.

### Offline

The same page is in `lookout-0.7.0-installer.zip` from [the release](../../releases/latest): unzip it, run
`python3 -m http.server 8765 --bind 127.0.0.1` in that folder and open `http://127.0.0.1:8765`. Opening `index.html`
straight from the folder does not work.

Built on the [ESP32-C5-BSP](https://github.com/slickrick773/ESP32-C5-BSP) web doctor and Espressif's esptool-js.

<details>
<summary><b>What each file in the release is</b></summary>

| File | What |
| --- | --- |
| `lookout-0.7.0-installer.zip` | The flasher and its images, to run offline |
| `lookout-0.7.0-card.zip` | What goes in a card's top folder: the makers' names and the signed node images |
| `lookout-0.7.0-nodes.bin` | The node images as the handheld's own flash carries them |
| `lookout_board_1.bin` `lookout_board_1.upd` | The 4.3" board's own update and its signed description, for its card or for CHECK ONLINE |
| `lookout_board_2.bin` `lookout_board_2.upd` | The handheld's, the same |
| `lookout-0.7.0-papers.zip` | The disclaimer, the credits and the licences' texts |
| `lookout-0.7.0-handheld-relink.zip` `lookout-0.7.0-node-xiao-relink.zip` `lookout-0.7.0-node-tdongle-relink.zip` | Each image's compiled parts, the source of the Arduino core and its libraries, and the script that links them again |
| `SHA256SUMS.txt` | Checksums of all of the above |

</details>

## How it was checked

- Against Skinwalker: 307 of the 314 rules the list held at v0.1.0 were sent over the air from its handheld and
  matched here. What came since is in the release notes: [v0.2.0](docs/releases/v0.2.0.md), [v0.3.0](docs/releases/v0.3.0.md),
  [v0.4.0](docs/releases/v0.4.0.md), [v0.5.0](docs/releases/v0.5.0.md), [v0.6.0](docs/releases/v0.6.0.md),
  [v0.6.1](docs/releases/v0.6.1.md), [v0.7.0](docs/releases/v0.7.0.md).
- On rides: up to twelve nodes, about 13,000 networks and 5,000 to 7,000 Bluetooth addresses in eleven to twelve
  minutes, no card error.

## Its other half

<p align="center"><img src="media/skinwalker-boot.png" width="360" alt="Skinwalker's boot screen"></p>

[Skinwalker](https://github.com/slickrick773/skinwalker) is the test transmitter built against Lookout. It wears the signals Lookout is meant to catch, so the
watch list gets proven on the air and not on paper.

## Build it

The source is all here, the kit it is built on included (`kit/`). You need [PlatformIO](https://platformio.org) and,
for the desk tests, Make, a C++17 compiler, Python 3, Node and OpenSSL.
The desk tests run with GCC on Linux and Apple Clang on macOS. Clang treats warnings as errors.
GCC reports warnings and keeps building. Use `make test STRICT=1` to treat warnings as errors with either compiler.

```sh
make test                                        # desk tests, no board needed
pio run -d firmware/ws_c5_35 -e lookout          # the handheld
pio run -d firmware/xiao_c5_node -e node         # a node on a XIAO ESP32-C5
pio run -d firmware/xiao_c5_node -e node_tdongle # a node on a T-Dongle-C5
idf.py --preview -C firmware/s31_43c_manager -B $PWD/build/s31_43c build  # the 4.3" board: ESP-IDF 6.1
idf.py --preview -C firmware/s31_zero_node -B $PWD/build/s31_zero_node build  # the ESP32-S31-Zero node: ESP-IDF 6.1
```

| Path | What |
| --- | --- |
| `src/` | The pages and the detector, with no board in them |
| `firmware/` | The board builds: the handheld, the nodes and the 4.3" board |
| `kit/` | Skateboard: screens, tables, matching and the radio code for the chip |
| `tests/` | Desk tests |
| `web/flasher/` | The flasher page |
| `docs/` | What each part does |

## Send a change

Pull requests are welcome. Run `make test` first. No real device addresses, places or captures in anything you
send: tests use made-up ones. A change under `kit/` is fine to send; say so and it gets carried into the kit.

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
