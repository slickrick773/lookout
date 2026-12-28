# Pair your boards

Your handheld, 4.3" board and nodes talk to each other by radio. Out of the box anyone near with the right radio can read that, and another
Lookout can give your boards orders. Paired, they share one secret key: everything they say to each other is encrypted, and what a
stranger's board says is refused.

You do it once. You need the cable, because the key never goes by radio.

## How

1. Put v0.5.0 on every board, nodes included. A node takes a key from build 29; an ESP32-S31-Zero always does.
2. Plug the boards into the computer: the 4.3" board or a handheld, and the ones to pair. A powered hub takes many at once. A
   charging splitter does not do: it carries data to one port.
3. Open the [flasher](https://slickrick773.github.io/lookout/) in desktop Chrome or Edge and go to step 4. Press **Add a board** once for each board and
   choose it in the list. The browser remembers it.
4. On the board with the screen: SETTINGS, NODES + PHONE, PAIRING. Press **NEW KEY** the first time.
5. Press **Pair** on the page, then **GIVE KEY** on the screen. It gives the key for one minute.
6. The page shows six digits for each board. They are the same everywhere, and the same as on the screen.

More boards than the hub holds: do them in batches. The key stays the same; press GIVE KEY again for each batch.

A new node: write it, leave it plugged in, press RST, then do steps 3, 5 and 6.

Without the browser: `python3 tools/pair.py` from a copy of this repository does the same for every board plugged in (it needs `pyserial`).
`--who` only asks each board what it is and shows its digits.

## On the PAIRING page

| Row | What |
| --- | --- |
| KEY | Six digits that stand for the key. They do not give it away. NONE: this board talks unlocked. |
| GIVE KEY | Says the key on this board's cable, for one minute |
| NODES HERE | How many nodes are paired, and how many are OPEN: they have no key |
| PAIRED ONLY | On: no node without the key is taken. Turn it on once all of yours are paired. |
| SEND ALERTS | On the 4.3" board: whether it tells your handhelds what it found |
| NEW KEY | Makes another key. Every other board has to be paired again. |
| FORGET KEY | Back to unlocked |
| NEARBY | ANOTHER KEY: paired boards that are not yours are in range |

## Good to know

- **Pair the handheld and the 4.3" board both.** Once one of them has the key it no longer talks to the other without it.
- **Lost a board, or the key?** Make a NEW KEY and pair the rest again. There is no copy of the key on the card.
- **A node forgets its key** with `python3 tools/pair.py --forget`, while it is on the cable.
- The computer that pairs holds the key in memory for a moment. The page does not save it, show it or send it anywhere.

## What it does not do

- It does not hide that your boards are there, and it does not stop jamming.
- Somebody who has one of your boards in hand can read the key out of it.
- While PAIRED ONLY is off, a stranger's board can pose as a node with no key and hand over made-up networks. It cannot read or command yours.
- The phone link and the uploads are not part of it.
