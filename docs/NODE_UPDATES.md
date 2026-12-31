# Updating the nodes over the air

A handheld, the 3.5" or the 4.3", gives its radio nodes a new image of their firmware by radio, one node at a time, so that a new node build does not mean every node on USB. This page is how it works and how to use it.

Nodes take an image this way from **build 11**. A node on an older build is updated by USB once, and from then on by radio.

## What it takes

**With firmware from a release, skip steps 1 to 3.** Copy the files of `lookout-VERSION-card.zip` to the top folder of the card, in the board that runs
the nodes, then do step 4. Steps 1 to 3 are for people who build all their boards' firmware themselves: a release's boards refuse images signed with
another key.

1. **Once, on the computer that builds:** `python3 tools/node_image.py key`. It makes the signing key in the home folder (`~/.lookout/node_update_key.pem`, or the file `LOOKOUT_NODE_KEY` names) and writes its public half to `src/node_update_key.h`. The key is never replaced by the tool. Keep a copy of it somewhere safe: nodes take only images signed with it, and a node whose key is lost is updated by USB again.
2. **For each new node build:** build it, then `python3 tools/node_image.py sign IMAGE --out FOLDER` for each board's `firmware.bin`. It writes two files a board: `lookout_node_1.bin` and `lookout_node_1.upd` for the XIAO, `lookout_node_2.bin` and `lookout_node_2.upd` for the T-Dongle, `lookout_node_3.bin` and `lookout_node_3.upd` for the ESP32-S31-Zero. The board and build are read out of the image itself.
3. Copy those files to the top folder of the handheld's card.
4. On the handheld: stop any recording, then SETTINGS, NODES + PHONE, NODE UPDATE, START.

**Steps 2 and 3 in one, and what a release ships.** `python3 tools/card_pack.py --build --to FOLDER` builds both C5 node images, takes the ESP32-S31-Zero's from its ESP-IDF build folder (`build/s31_zero_node`), signs each with `tools/node_image.py sign`, adds the makers' names (`vendors.bin`, from `--names`, `--manuf` or tshark itself) and writes the **card pack**: `build/card-pack/lookout-VERSION-card/` and the same as a zip, holding what goes in the card's top folder and `lookout_card.json`, a list of each file's size, SHA-256 and what it is (the board and build of an image, how many prefixes the names hold and the day they were exported). `--to FOLDER` copies the pack into a card's top folder, reads each file back and compares it by SHA-256, removes the dot files macOS leaves beside them, and says what it replaced; it does not eject the card. `--check FOLDER` says what a card holds against a pack and writes nothing; `--pack` names a pack already made, a folder or a zip. A release carries the zip beside its firmware zips, listed in `SHA256SUMS.txt`, made from that release's own two node images (`--image`, once for each).

**Before START, the handheld says what its card holds.** NODE UPDATE shows the live nodes by build with how many are older than the card's image for their kind (`12 ON 20`, `12 OLDER THAN THE CARD'S 21`) and each image's build; SETTINGS, ABOUT shows the same builds and whether the names file is there (`58401 PREFIXES`, `NONE`, `NO CARD`). These are the files' own words, read once for each time the card is mounted: a description, and whether the image beside it is the size it names. The image is read through, and its signature checked, only after START, as below. The ESP32-S31-Zero's builds are numbered apart, from 3101, and are set beside its own image. Which of the two C5 boards a node is, the handheld does not know until then, so those are set beside the later of the card's two C5 builds.

The handheld restarts to do only this (no scanning, no Bluetooth, nothing recorded) and shows:

- **XIAO IMAGE, DONGLE IMAGE, S31 IMAGE**: `BUILD n` for an image found good; `NONE`; `BAD FILE` (the description does not read, or there is no image beside it); `NOT THE SAME` (the image is not the size or SHA-256 its description says); `NOT SIGNED` (not this key's signature).
- **NOW** (under the state itself): what is happening: `WAITING`, `OFFERING`, `FETCHING n %`, `RESTARTING`, `ON TRIAL`, `ALL DONE`.
- **NODES HEARD, UPDATED, UP TO DATE, TO DO**, and when there are any: **NEED USB** (older than build 11), **NO IMAGE** (none on the card for that board), **FAILED**, and **LAST FAILURE** with the reason.

STOP goes back to Lookout. So does half an hour.

## How one node is updated

1. The handheld answers the node's hello with an `Update` frame (Skateboard, `core/node_link.h`): the board the image is for, its build, size and SHA-256, a signature over those, and the name, passphrase and port of the handheld's own access point. No part of the image goes over the node link.
2. The node refuses unless the image is for its board, of a later build than its own, small enough, and signed by the key whose public half it carries. It says which (`WRONG BOARD`, up to date, `TOO LARGE`, `NOT SIGNED`).
3. It joins the access point (on the meeting channel, so the link goes on working), fetches the image into the flash's other place, and checks its size and SHA-256 against the offer. The image that is running is never written.
4. Only then is the new place made the one to start from, and the node restarts into it.
5. The new image starts **on trial**. It is kept when a handheld has acknowledged a hello from it. If three minutes pass without that, it gives itself up and the node restarts into the image before it. If it restarts for any reason first (a crash, power), the bootloader goes back by itself.

## What can go wrong, and what then

| What | The node afterwards |
| --- | --- |
| It cannot join, the connection is cut, power goes while fetching | Runs the image it had. Tried again, three times in all. |
| What it fetched is not the size or SHA-256 offered | The same: nothing was made to start. |
| The new image does not start, or crashes, or never reaches a handheld | Back on the image before it. |
| The signature is not the key's | Refused before anything is fetched. Not tried again. |

## Paired boards

A board with a key updates its paired nodes over the locked link, and also nodes with no key while PAIRED ONLY is off. So update first, then
[pair](PAIR_YOUR_BOARDS.md): a node takes a key from build 29 (the ESP32-S31-Zero from its first release).

## Two boards that manage nodes

**While any node is on build 25 or older, switch NODES off on every other board before you start an update.** Such a node takes an Assign from
any board that manages, so another one close by can take it in the middle: the page then waits with one left to do and says WENT QUIET, though
the node has the new build.

From build 26 a node with a board answers no other board's Assign (`src/node_board_choice.h`). From build 23 it also remembers its board through
the restart that ends an update (`src/node_kept_handheld.h`): it says its first Hellos to that board alone, and lets go after fifteen visits
unanswered. Power really going leaves it anyone's again.

## A node by USB after it has been updated by radio

A node that has taken an image by radio may be running from the flash's second place, and a USB write of the application alone goes to the first. Clear the record of which place to start from in the same sitting (`esptool erase-region 0xe000 0x2000`, then the write at `0x10000`), or the node starts the image the radio gave it and the one just written sits unused.

## What is kept where

- The **private key** is on the building computer, outside the repository. It is in no image.
- The **public key** is in the repository and in every node and handheld image. It is not a secret.
- The access point's **name and passphrase** are made at random by the handheld for each run and kept nowhere. They go to a node in the `Update` frame. Between [paired boards](PAIR_YOUR_BOARDS.md) that frame is encrypted; otherwise anyone near can read it, join that network and get in the way of the update, but not change it: what a node will run depends on the signature alone.
- The images and descriptions on the card are not secret either.
- The serial port of either board gets counts, builds and steps: no address and no network name.

<a id="images-in-the-handhelds-own-flash"></a>

## Images in the 3.5" handheld's own flash

Writing a 3.5" handheld brings the C5 nodes' build that goes with it, so updating those needs no card. The ESP32-S31-Zero's image does not fit beside
them and is on the card alone.

- **Where.** A part of the 3.5" handheld's flash named `nodes` (type `0x40`, read only), from `0xC20000` to the end of the 16 MB: 4,063,232 bytes. Every
  part before it is where it was in Lookout's older layout, so saved settings and the program do not move.
- **What goes in it.** `python3 tools/node_pack.py pack FOLDER --out nodes.bin`, where FOLDER is what `node_image.py sign` wrote. One sector says
  what is where, then come the images, each description kept as it was signed (`src/node_pack.h`). The tool signs nothing and does not read the
  private key. It stops at an image that is not the one its description says, or is not signed by the key in `src/node_update_key.h`. Sign once
  for a release, and make both the card's files and this one from that signing.
- **Which image is offered.** The firmware's and the card's are each checked whole. Of two good ones for a board the later build is offered, and the
  firmware's when they are the same build. Under each image the page says `IN THE FIRMWARE` or `ON THE CARD`, and what the other holds
  (`CARD: BUILD 20`, `FIRMWARE: NOT SIGNED`).
- **A whole write** is five pieces: `0x2000` `bootloader.bin`, `0x8000` `partitions.bin`, `0xE000` the start-up choice (8,192 bytes, blank),
  `0x10000` `firmware.bin`, `0xC20000` `nodes.bin`. The flasher page always writes all five.
- **A board on the older layout** is read as a 3.5" handheld. Its table is not the pack's, so the page asks for a tick and Write waits for it. The saved
  settings at `0x9000` are not touched. A board that carried another product asks for the same tick, and what that product saved is not kept.
- **Nothing is taken for being there.** Only the pack's own mark, the check at the end of its first sector and its lengths, and then each image's
  description, signature, length and SHA-256. Anything else at that place is "no pack", and the card is used.
- **The program alone leaves the node images as they were.** The part is read only to the 3.5" handheld. Write `nodes.bin` whenever the node build
  changes, or put the later build on the card: it is offered in place of the older one.
- **In a release.** `tools/card_pack.py` makes `lookout-VERSION-nodes.bin` beside the card pack, from the very files it has just signed, and writes
  its size and SHA-256 into the card pack's list. `web/flasher/assemble.py --nodes FILE` puts it in the 3.5" handheld's installer pack once every
  image in it is found signed, for a node board with a pack of its own, and built from the commit checked out.

## From the 4.3 inch board

The board that manages nodes gives them an image from its own card too: NODES, UPDATE, START. The card's files, what is checked, whose turn it is
and a node's side are as above. The board does not restart: it checks the card while it goes on managing, and only with a good image does it stop
managing, raise the access point and offer. It manages again on STOP, after half an hour, after five minutes with no node, or by itself once no
node is left to update (`src/manager_update.h`).

## Bench builds

- `node_update_bench_later` (node): the same node claiming a later build, to have something to offer.
- `node_update_bench_never_keeps` (node): a build that never keeps itself and waits twenty seconds, to see a node go back.
- `lookout_node_update_bench` (3.5" handheld): offers an image whose signature or SHA-256 it found wrong, so that what refuses it is the node.

## Not built

- More than one node fetching at a time. Several in one sitting go one after the other, about half a minute each.
- Showing each node by name on the page: it shows counts.
