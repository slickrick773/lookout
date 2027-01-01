# Pair your boards

Your handhelds, 3.5" and 4.3", and your nodes talk to each other by radio. Out of the box anyone near with the right radio can read that, and another
Lookout can give your boards orders. Paired, they share one secret key: everything they say to each other is encrypted, and what a
stranger's board says is refused.

One key, made once, for all your boards. You need the cable, because the key never goes by radio.

**Every board you add later needs that same key.** A 3.5" handheld without it gets no nodes and no word from the 4.3" handheld, and the 4.3"
handheld gets no position from it.

## How

1. Put v0.5.0 or later on every board, nodes included; v0.6.1 on the ones with a screen, for the warnings and TURN ON below. A node takes a key from build 29; an ESP32-S31-Zero always does.
2. Plug the boards into the computer: a handheld of either size, and the ones to pair. A powered hub takes many at once. A
   charging splitter does not do: it carries data to one port.
3. Open the [flasher](https://slickrick773.github.io/lookout/) in desktop Chrome or Edge and go to step 4. Press **Add a board** once for each board and
   choose it in the list. The browser remembers it.
4. On the board with the screen: SETTINGS, NODES + PHONE, PAIRING. The first time ever, press **NEW KEY**. Never press it on a board you are adding.
5. Press **Pair** on the page, then **GIVE KEY** on the screen. It gives the key for one minute.
6. The page shows six digits for each board. They are the same everywhere, and the same as on the screen.
7. A 3.5" handheld that took the key asks **WORK WITH THE OTHERS?** Press **TURN ON**: NODES and SHARE POSITION go on. The 4.3" handheld gets its position from the 3.5" handheld, so without SHARE POSITION it has none.

More boards than the hub holds: do them in batches. The key stays the same; press GIVE KEY again for each batch.

Without the browser: `python3 tools/pair.py` from a copy of this repository does the same for every board plugged in (it needs `pyserial`).
`--who` only asks each board what it is and shows its digits.

## A new handheld, when your boards are already paired

1. Write it with the flasher. Leave it plugged in. When the page asks about paired boards, press **Yes**.
2. Plug in a board that has the key, a handheld of either size, and add it on the page.
3. Press **Pair** on the page, then **GIVE KEY** on the board that has the key. Not NEW KEY.
4. On the new 3.5" handheld press **TURN ON**.

The nodes need nothing: they have the key already.

## A new node

Write it, leave it plugged in, press RST, then do steps 3, 5 and 6.

## On the PAIRING page

| Row | What |
| --- | --- |
| KEY | Six digits that stand for the key. They do not give it away. NONE: this board talks unlocked. |
| GIVE KEY | Says the key on this board's cable, for one minute |
| SET UP | On a paired 3.5" handheld with NODES or SHARE POSITION off: turns both on |
| NODES HERE | How many nodes are paired, and how many are OPEN: they have no key |
| PAIRED ONLY | On: no node without the key is taken. Turn it on once all of yours are paired. |
| SEND ALERTS | On the 4.3" handheld: whether it tells your 3.5" handhelds what it found |
| NEW KEY | Makes another key, and asks first. Every other board has to be paired again. |
| FORGET KEY | Back to unlocked |
| NEARBY | ANOTHER KEY: paired boards with a key this one does not have are in range. NOT PAIRED, on the 4.3" handheld: a 3.5" handheld near it has no key |

## When a board says NOT PAIRED

- **NOT PAIRED** on a 3.5" handheld's Home: it has no key, and paired boards are near. If they are yours, tap it and give this 3.5" handheld the key as above. It hears them only with NODES on. If they are somebody else's, leave it be.
- **3.5" HANDHELD NOT PAIRED** on the 4.3" handheld: a 3.5" handheld near it is sharing its position without the key, and it is not taken. Give that 3.5" handheld the key.

## Good to know

- **Pair both handhelds, the 3.5" and the 4.3".** Once one of them has the key it no longer talks to the other without it.
- **Lost a board, or the key?** Make a NEW KEY and pair the rest again. There is no copy of the key on the card.
- **A node forgets its key** with `python3 tools/pair.py --forget`, while it is on the cable.
- The computer that pairs holds the key in memory for a moment. The pairing step does not save it, show it or send it anywhere.
- **The flasher's backup file does hold the key** of a paired board, and so does the board's own memory. Treat that file as you would the board.
- **Put a backup back on a paired board?** Pair that board again straight after, with GIVE KEY on it or on another. Until then, what somebody recorded of
  its radio before could be played to your boards again.
- **Giving a board away?** FORGET KEY takes the key out of use, but a flash reader may still find it in the memory. Erase the whole board (`esptool erase_flash`), or make
  a NEW KEY for the rest.

## What it does not do

- It does not hide that your boards are there, and it does not stop jamming.
- Somebody who has one of your boards in hand can read the key out of it.
- While PAIRED ONLY is off, a stranger's board can pose as a node with no key and hand over made-up networks. It is also told what any
  node is: which channels to listen on, and, while you update nodes, the name and password of the network made for that update. It cannot read where you are or your
  alerts, cannot command your boards, and is not told what you are finding. Made-up nodes can also fill the 32 places there are, so that one of yours that comes later finds none.
  PAIRED ONLY on ends all of it.
- The phone link and the uploads are not part of it.
