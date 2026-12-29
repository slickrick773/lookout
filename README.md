# Lookout

They have been watching you for years. Lookout watches back.

<p align="center"><img src="media/lookout-boot.png" width="480" alt="Lookout's boot screen"></p>

A handheld detector on the Waveshare ESP32-C5-Touch-LCD-3.5. It listens to Wi-Fi on 2.4 and 5 GHz and to
Bluetooth, checks what it picks up against a watch list, and tells you what is near: HIGH, MED or LOW. Scanning is
passive by default.

**[Flash it](https://slickrick773.github.io/lookout/)** · [Get v0.6.1](../../releases/latest) · [Release notes](docs/releases/v0.6.1.md)

## What it looks for

315 entries on the watch list: 210 makers' address blocks, 84 Bluetooth signs, 20 network names, one frame rule.

- Plate readers and their battery packs.
- Dash, body and action cameras.
- Trackers that stay near you.
- Drones, and the place they give up: the pilot, the take-off spot or a fixed point.
- Camera glasses, hacker tools, vehicle routers, adult toys.
- With an ESP32-S31-Zero node: Bluetooth Classic, and in it the serial radios found in fuel-pump card skimmers.
- Three things told from the air itself, not from the list: a Pwnagotchi's beacon, a run of disconnect frames
  aimed at one network, an open network wearing a locked one's name.

Switch any family off.

## What it does

![HOME, one alert and FIND](docs/releases/v0.3.0/sheet-1.png)

![RADAR, SPECTRUM and DRIVE](docs/releases/v0.3.0/sheet-2.png)

![ALERTS, and two told from the air: an evil twin and a Pwnagotchi](docs/releases/v0.3.0/sheet-3.png)

On the 4.3" board:

![HOME, DRIVE on a map, NODES and RADAR on the 4.3" board](docs/releases/v0.4.0/board-sheet.png)

Desk drawings: the devices and the drive are made up. The map is downtown Chicago, © [OpenStreetMap](https://www.openstreetmap.org/copyright) contributors. The film: [watch it](https://slickrick773.github.io/lookout/film/lookout-0.3.0-portrait.mp4) (51 s, no
sound, upright for a phone).

- **Alerts.** Alerts first, the rest under them. Each says what it is, why it matched and which radio heard it. ACK
  clears one from the page; the list remembers.
- **FIND.** Hunt one device by signal. Fit a directional antenna, turn once on the spot, and a mark shows its best guess at the bearing.
- **RADAR.** Up to 512 contacts on one scope. Wi-Fi squares, Bluetooth diamonds, alerts big and in their colour,
  names where they give one. Louder is nearer the middle. Standing still it is range only, and says so. Turn once,
  slowly, with a directional antenna, and what it heard clearly all the way round moves to its estimated bearing. It listens
  faster for Wi-Fi while you turn. Tap the counts to drop Wi-Fi or Bluetooth, HEARD for only the named or only the
  alerts, RANGE for only what is near or close. No filter hides an alert.
- **SPECTRUM.** Both Wi-Fi bands, drawn from the radio's own samples.
- **Lists.** WI-FI, BLE, CLIENTS, PROBES, CHANNELS, and a device's signal HISTORY.
- **Recording.** REC writes the drive to the microSD card in WiGLE's format, GPS track and all. POI marks a spot. A
  saved drive opens on its numbers and its track. CAPTURE writes a file for Wireshark; off until you ask.
- **Uploads.** WiGLE, WarDrift, WDG Wars. Over your own Wi-Fi, only when you say.
- **Phone.** Shows up to WarDriveGo or Biscuit over Bluetooth and streams what it hears.
- **Radio nodes.** Seeed XIAO ESP32-C5 boards and the LilyGO T-Dongle C5 sweep the Wi-Fi channels for the handheld
  and can listen for Bluetooth. A node only listens until its handheld says otherwise. It does call out for a
  handheld by radio whenever it has power. The handheld updates them by radio with the signed images it carries.
- **Paired boards.** One secret key for your set. Your boards then talk encrypted, and take no orders from anybody else's.
  The key goes in by cable. [How to pair](docs/PAIR_YOUR_BOARDS.md).
- **Bluetooth Classic.** The handheld's radio cannot hear it. A Waveshare ESP32-S31-Zero as its node can, and the handheld then
  tells a skimmer's kind of radio as SKIMMER?. It calls out to do it. [What it is and what it sends](docs/ZERO_NODE.md).
- **A bigger screen, if you want one.** Lookout also runs on a 4.3" board, the Waveshare ESP32-S31-Touch-LCD-4.3C. It manages the radio nodes,
  shows the same pages with room to read them and draws your drive on a map. It has no GPS and no 5 GHz of its own: a
  handheld close by gives it both. [What it needs and how to set it up](docs/BOARD_43.md).
- **Scan plan.** BALANCE, EVEN, LINGER, or CUSTOM, where you choose how often each group of channels is visited
  and the page says what a pass then costs. Left on EVEN or LINGER, a recording at car speed goes to BALANCE by
  itself. CUSTOM stays as you set it.
- **Glossary, on the board.** TERMS, GEAR, MAKERS, LORE. What each thing is, who makes it, and why you would want to know.
- Nine colour themes, a time zone for the clock, portrait and landscape.

## What you need

- A Waveshare ESP32-C5-Touch-LCD-3.5.
- A microSD card to record.
- A Quectel LC76G GPS on the board's I2C header, for places and the clock.
- Optional: radio nodes, a battery.
- Optional: a Waveshare ESP32-S31-Touch-LCD-4.3C, for the bigger screen. It works beside a handheld and does not replace one.
- Optional: a Waveshare ESP32-S31-Zero, for Bluetooth Classic. It needs no 4.3" board.
- Optional: a printed case with room for a battery and GPS: [GitHub](https://github.com/slickrick773/waveshare-c5-35-battery-case), [MakerWorld](https://makerworld.com/en/models/3871491-battery-case-for-waveshare-esp32-c5-touch-lcd-3-5).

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

**After that, the handheld can update itself.** SETTINGS, NODES + PHONE, BOARD UPDATE. CHECK CARD looks for `lookout_board_2.upd` and
`lookout_board_2.bin` in the card's top folder; CHECK ONLINE asks this project's latest release, over the Wi-Fi in your
[keys file](docs/UPLOADS.md). It restarts to look, and scans nothing meanwhile. Only an image signed with Lookout's key is taken. The new
one starts on trial: if it does not run well for a minute, the old one comes back. The flasher is still the way to change the node images the handheld carries.

Offline, the same page is in `lookout-0.6.1-installer.zip` from [the release](../../releases/latest): unzip it, run
`python3 -m http.server 8765 --bind 127.0.0.1` in that folder and open `http://127.0.0.1:8765`. Opening `index.html`
straight from the folder does not work.

Built on the [ESP32-C5-BSP](https://github.com/slickrick773/ESP32-C5-BSP) web doctor and Espressif's esptool-js.

## In the release

| File | What |
| --- | --- |
| `lookout-0.6.1-installer.zip` | The flasher and its images, to run offline |
| `lookout-0.6.1-card.zip` | What goes in a card's top folder: the makers' names and the signed node images |
| `lookout-0.6.1-nodes.bin` | The node images as the handheld's own flash carries them |
| `lookout_board_1.bin` `lookout_board_1.upd` | The 4.3" board's own update and its signed description, for its card or for CHECK ONLINE |
| `lookout_board_2.bin` `lookout_board_2.upd` | The handheld's, the same |
| `lookout-0.6.1-papers.zip` | The disclaimer, the credits and the licences' texts |
| `lookout-0.6.1-handheld-relink.zip` `lookout-0.6.1-node-xiao-relink.zip` `lookout-0.6.1-node-tdongle-relink.zip` | Each image's compiled parts, the source of the Arduino core and its libraries, and the script that links them again |
| `SHA256SUMS.txt` | Checksums of all of the above |

## How it was checked

- Against Skinwalker: 307 of the 314 rules the list held at v0.1.0 were sent over the air from its handheld and
  matched here. What came since is in the release notes: [v0.2.0](docs/releases/v0.2.0.md), [v0.3.0](docs/releases/v0.3.0.md),
  [v0.4.0](docs/releases/v0.4.0.md), [v0.5.0](docs/releases/v0.5.0.md), [v0.6.0](docs/releases/v0.6.0.md),
  [v0.6.1](docs/releases/v0.6.1.md).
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
