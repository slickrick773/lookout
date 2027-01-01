# The flasher, and the files in a release

**[slickrick773.github.io/lookout](https://slickrick773.github.io/lookout/)**, in desktop Chrome or Edge. Nothing to install. It flashes both handhelds and the nodes.

1. Plug the board in and pick its pack.
2. Connect.
3. Type the end of the address it shows, and tick which board it is.
4. Write.

Before it writes, it sends a file with the board's saved settings to your downloads folder. Keep that file to yourself.

**If a board does not answer,** put it in download mode by hand: hold BOOT, tap RST, release BOOT, then connect.

## What it does, step by step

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

## Makers' names and node files for the card

Optional: the makers' names (`vendors.bin`) and the nodes' update files. Without the names, VENDOR shows UNKNOWN, and scans and alerts still work.

1. Download `lookout-VERSION-card.zip` from [the release](https://github.com/slickrick773/lookout/releases/latest) and unzip it on the computer.
2. Copy the files inside its folder, not the folder, to the card's top folder.

For the 3.5" handheld the flasher can do it through the cable: step 3 on the page. [Make the names file yourself](VENDOR_NAMES.md).

## Update from the card

BOARD UPDATE is on the 3.5" handheld from v0.6.0 and on the 4.3" one from v0.4.0. An older one needs the flasher once.

1. Get two files from [the release](https://github.com/slickrick773/lookout/releases/latest) and copy them to the card's top folder:
   - 3.5" handheld: `lookout_board_2.bin` and `lookout_board_2.upd`
   - 4.3" handheld: `lookout_board_1.bin` and `lookout_board_1.upd`
2. On the handheld: SETTINGS, NODES + PHONE, BOARD UPDATE, **CHECK CARD**.

CHECK ONLINE needs no files, only your Wi-Fi in the [keys file](UPLOADS.md). The 4.3" handheld joins 2.4 GHz networks only.

## Run it offline

The same page is in `lookout-VERSION-installer.zip`. Unzip it, run this in that folder, and open `http://127.0.0.1:8765`:

```sh
python3 -m http.server 8765 --bind 127.0.0.1
```

Opening `index.html` straight from the folder does not work.

## What each file in a release is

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

Built on the [ESP32-C5-BSP](https://github.com/slickrick773/ESP32-C5-BSP) web doctor and Espressif's esptool-js.
