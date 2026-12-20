# Updating the nodes over the air

A handheld gives its radio nodes a new image of their firmware by radio, one node at a time, so that a new node build does not mean every node on USB. This page is how it works and how to use it.

Nodes take an image this way from **build 11**. A node on an older build is updated by USB once, and from then on by radio.

## What it takes

1. **Once, on the computer that builds:** `python3 tools/node_image.py key`. It makes the signing key in the home folder (`~/.lookout/node_update_key.pem`, or the file `LOOKOUT_NODE_KEY` names) and writes its public half to `src/node_update_key.h`. The key is never replaced by the tool. Keep a copy of it somewhere safe: nodes take only images signed with it, and a node whose key is lost is updated by USB again.
2. **For each new node build:** build it, then `python3 tools/node_image.py sign IMAGE --out FOLDER` for each board's `firmware.bin`. It writes two files a board: `lookout_node_1.bin` and `lookout_node_1.upd` for the XIAO, `lookout_node_2.bin` and `lookout_node_2.upd` for the T-Dongle. The board and build are read out of the image itself.
3. Copy those files to the top folder of the handheld's card.
4. On the handheld: stop any recording, then SETTINGS, NODES + PHONE, NODE UPDATE, START.

The handheld restarts to do only this (no scanning, no Bluetooth, nothing recorded) and shows:

- **XIAO IMAGE, DONGLE IMAGE**: `BUILD n` for an image found good; `NONE`; `BAD FILE` (the description does not read, or there is no image beside it); `NOT THE SAME` (the image is not the size or SHA-256 its description says); `NOT SIGNED` (not this key's signature).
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

## A node by USB after it has been updated by radio

A node that has taken an image by radio may be running from the flash's second place, and a USB write of the application alone goes to the first. Clear the record of which place to start from in the same sitting (`esptool erase-region 0xe000 0x2000`, then the write at `0x10000`), or the node starts the image the radio gave it and the one just written sits unused.

## What is kept where

- The **private key** is on the building computer, outside the repository. It is in no image.
- The **public key** is in the repository and in every node and handheld image. It is not a secret.
- The access point's **name and passphrase** are made at random by the handheld for each run and kept nowhere. They go to a node in the `Update` frame, which anyone near can read: the passphrase keeps nothing secret, and nothing depends on it. What a node will run depends on the signature alone.
- The images and descriptions on the card are not secret either.
- The serial port of either board gets counts, builds and steps: no address and no network name.

## Bench builds

- `node_update_bench_later` (node): the same node claiming build 15, to have something to offer a build 14 node.
- `node_update_bench_never_keeps` (node): build 16 that never keeps itself and waits twenty seconds, to see a node go back.
- `lookout_node_update_bench` (handheld): offers an image whose signature or SHA-256 it found wrong, so that what refuses it is the node.

## Not built

- The handheld updating itself this way.
- More than one node fetching at a time. (Several nodes in one sitting, one after the other, is how it works: six were done so on 2026-12-07.)
- Showing each node by name on the page: it shows counts.
