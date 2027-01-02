# The card's small files through the cable

The card's top folder needs a few files that were copied with a card reader: `vendors.bin` (makers' names) and the node update files `lookout_node_N.bin` and `lookout_node_N.upd`. A computer can put them there through either handheld's USB cable.

```
python3 tools/card_send.py PORT vendors.bin lookout_node_1.bin lookout_node_1.upd
```

A browser does the same with `web/flasher/card_put.mjs` (Web Serial), and the flasher page uses it for a release's whole card pack (its step 3; "The flasher" below). The board's side is `src/card_put.h`, run by `firmware/ws_c5_35/src/card_put_run.h` on the 3.5" handheld and by `firmware/s31_43c_manager/main/manager_cardput_run.h` on the 4.3" handheld.

Both signed node images, 2.9 MB, took 42 seconds on a 3.5" handheld that went on scanning (one run).

## The protocol

1. Every line the computer sends is printable text: `put <body> <crc>` and a line end, the checksum being the CRC-32 of the body in eight hex digits. A file's own line ends and zero bytes never reach the port as themselves.
2. `b <name> <length> <sha256>` begins. The 3.5" handheld opens a temporary file, `lookout_put.tmp`.
3. `d <offset> <base64>` is a piece: 150 bytes as sent by both tools, 360 at most.
4. `e` ends. The 3.5" handheld reads the temporary file back from the card and compares its SHA-256 with the one named at the start.
5. `x` drops what was taken. `?` asks where it stands.
6. The 3.5" handheld answers each line with one line: `PUT,ok=<0|1>,at=<bytes taken>,why=<word>`. Counts and a word, never a name or a byte of a file.
7. `at` is where the next piece must start. A piece that is not the next one is written nowhere and answered with `at`, so a lost answer is settled by sending the same line again, and a line that arrives damaged (`why=crc`) by sending it again.
8. One line is in flight at a time. The 3.5" handheld's other lines (`MEM`, `LOG`, `BRIDGE` and the rest) go on between the answers; the tools take only a whole line of exactly the answer's form.
9. Only when the SHA-256 is right does the file get its name: the file already there steps aside to `<name>.old`, the new one takes the name, the old one goes. Cut the power at any step and the card holds the old file or the new one whole; a file left stepped aside is put back at the next begin (the desk cuts the power after every change).
10. A transfer no good line reaches for a minute is dropped and its temporary file removed.
11. `s <baud>` asks for another speed of the line, for a board whose cable is a serial line with a speed of its own (`card_send.py --baud`). The answer (`why=speed`) goes at the old speed and the change follows it; not with a file under way. A 3.5" handheld's USB port has no speed: it answers `why=form` and nothing changes.

## What it refuses

| `why` | When |
| --- | --- |
| `name` | Any name but `vendors.bin`, `lookout_node_1..3.bin`, `lookout_node_1..3.upd`, `lookout_board_1.bin`, `lookout_board_1.upd` (the 4.3" handheld's own update), `lookout_board_2.bin`, `lookout_board_2.upd` (the 3.5" handheld's), the card pack's `lookout_card.json` and `vendors_notice.txt`, and your own `lookout_watch.txt` ([what it is](WATCH_NAMES.md)). Any path. |
| `size` | No bytes; more than 8 MB of names, 3,264 KB of image (what a node's flash holds), 6,080 KB of a board's own image, 1,023 bytes of description, 2,048 bytes of watch names, 64 KB of list or notice; a piece past the end. |
| `nocard` | No card is mounted. |
| `recording` | A recording is running or closing. One that starts in the middle of a file drops the file. |
| `update` | The 3.5" handheld has restarted to update its nodes. |
| `busy` | Sending recordings, a capture, or the makers' names being read after a start (about half a minute): the tools ask again for 90 seconds. |
| `hash`, `swap`, `card` | The card does not hold what was sent, the name could not be given, or a write was refused. The old file stays. |

Anyone with the cable can replace these files and no others, and can read nothing. A node still takes an image only if its signature is the key's (`docs/NODE_UPDATES.md`).

## Why small pieces

The port's receive side is a queue of 256 bytes, a byte that finds it full is dropped, and nothing tells the computer to wait. So one line goes
at a time, answered before the next, and a line is 224 bytes at most, which the queue holds whole. It is text only, so nothing in a file can
upset the link. The tools give up on a piece after eight answers missed, two seconds each.

<a id="what-the-handheld-does-meanwhile"></a>

## What the 3.5" handheld does meanwhile

- The UI loop and the scans' tasks are unchanged and do no part of it. The port is read and the card written in the card's own task, the one place that writes the card.
- With no file arriving, a pass of that task looks at the port once. With one arriving, each pass stays on the port up to 150 ms, asleep a millisecond at a time when nothing is there, then serves the other writers and waits its usual 50 ms.
- The card is written 8 KB at a time, about every 55 pieces. Each write holds the bus the display shares for as long as a write takes.
- The line, the logic and the 8 KB buffer are one block of 8.8 KB in external memory.
- After new makers' names, what is held is not used any more, and the new file is read once the computer has been quiet five seconds.

## The flasher

The page has a third step, "The card's files": one button that puts a release's card pack on a running 3.5" handheld's card. What it decides and says is `web/flasher/card_step.mjs`; the lines are `card_put.mjs`; `app.mjs` gives it the port and the page's places.

### Where the card pack goes into `assemble.py`, and what is checked

```
python3 web/flasher/assemble.py OUT --handheld DIR --nodes build/card-pack/lookout-VERSION-nodes.bin \
    --card build/card-pack/lookout-VERSION-card --xiao DIR --tdongle DIR --manager43 DIR
```

`--card` takes the pack's folder as `tools/card_pack.py` left it, and goes with `--handheld`, `--manager43` or both. Its files are copied to `OUT/packs/handheld/card/` (`packs/manager43/card/` for the 4.3" handheld) and named in the `plan.json` beside it under `card`: the pack's name, and each file's name, size and SHA-256, in the order the page sends them (the notice and the names, the node files, `lookout_card.json` last). `OUT/packs/index.json` says the folder has a card pack (`card`: its name, how many files, how many bytes). Refused:

- a pack that is not whole by its own list (`lookout_card.json`: a file missing, or not the size and SHA-256 the list says);
- a pack made at another commit than the one checked out, or from a tree with changes;
- a name a 3.5" handheld does not take through its cable, or a file larger than it takes (the table above; a test holds `assemble.py`'s list against `src/card_put.h`);
- makers' names that are not a names file, or that come without their notice;
- a notice that still carries the line `tools/card_pack.py` marks `TO BE SETTLED BY THE OWNER`;
- a node image that is not the one its description says, is not signed by the key in `src/node_update_key.h`, is for a board with no pack of its own, is another product's or was built from another commit;
- a pack that is not of one signing with `--nodes` (the list's `flash` SHA-256 is not that file's);
- this computer's home folder path in any of its files.

`--bench` lets the unsettled notice and another commit through, for a bench's folder and never for a release. Without `--card` the folder is made as before: no `card` in the plan or the index, and card files an earlier run left there are taken away. The page then says the folder carries no card files, and its button stays off.

### What the page does

What follows names the 3.5" handheld. The 4.3" one goes the same way and is called by its own name, but for two things. Its port is a bridge chip's, called "USB Single Serial" in the
browser's list, and that is how the page knows which handheld it is and whose pack to read. And its cable is a serial line: before the first file the page asks for 921,600 baud
(`s`, above), closes the port and opens it again at that speed, and at the end asks for 115,200 again. If nothing answers at the faster speed it goes on at the usual one.

1. **The port.** The handheld the page last read, wrote or put files on, while the browser still shows that port; otherwise the browser's list. If Connect left the chip's loader on that port it is let go, and the page says to connect again before writing.
2. **The folder.** `packs/handheld/plan.json` (`packs/manager43/plan.json`) is asked for afresh and its `card` checked (`cardOf`): names and sizes a 3.5" handheld takes, each once.
3. **The 3.5" handheld.** The port is opened at 115200 with both control lines raised (a program keeps its lines to itself otherwise) and asked `?` until it answers, for 90 seconds. The port is kept open while it waits, since opening it may restart the board; it is opened again only when it goes away, as it does when RST is pressed. Only the port that was chosen is opened: once the browser has not shown it for five seconds, the page says to press the button again and choose it.
4. **The files.** Each is fetched and compared with the plan's size and SHA-256 before any is sent. Then they go one at a time, the small notice first, so that no card, a recording or a node update is told before anything large moves.
5. **While it runs.** A bar over all the bytes, which file and how far, time left once five seconds have gone by, a list of the files with where each stands, and Stop.

All of the pack is sent. The node files are sent even when the 3.5" handheld's own flash carries the same builds: the 3.5" handheld cannot be asked through the cable what its flash carries (it answers `put` lines with counts and a word, and prints one `NODEUPDATE,firmware_images` line of counts at a start), so the page has nothing to go by. They go after the names, so stopping once the names are there loses nothing a five-piece write did not already give.

What it says when it cannot go on:

| When | The page says |
| --- | --- |
| Nothing at all comes from the port in 90 seconds (the chip is still in its loader, or the program has not started) | "Nothing came from the board. If it was just written, press RST on it once, wait for its screen, and try again. Close anything else that uses the port." |
| Lines come and no answer (a radio node, another product, or a 3.5" handheld from before this) | "A board is there but does not answer. This step needs a 3.5" handheld running the Lookout in this folder or a later one; a radio node has no card. Write the pack to the 3.5" handheld first, or use a card reader." |
| The port will not open | "The port could not be opened. Close anything else that uses it, or unplug the board and plug it in again. Then try again." |
| The browser no longer shows the port | "The board went away and the browser cannot tell which one came back. Press the button again and choose it." |
| `nocard` for 90 seconds (while it asks: "The 3.5" handheld finds no card. Put the card in. Still asking…") | "Stopped at FILE: There is no card in the 3.5" handheld. Put a card in and try again." |
| `busy` for 90 seconds (while it asks: "The 3.5" handheld is busy with its card. After a start that takes about half a minute. Still asking…") | "Stopped at FILE: The card is taken up with something else. Try again in a minute." |
| `recording` | "Stopped at FILE: A recording is running. Stop it first." |
| `update` | "Stopped at FILE: The 3.5" handheld is updating its nodes. Wait for it, or press STOP." |
| `hash`, `card`, `swap` | The 3.5" handheld's word for it ("What the card holds is not what was sent. The old file is still there."), then "The card may be failing. Try again, or use a card reader." or the like. |
| `name` or `size` for one file (a Lookout that does not know that file) | That file is passed over and the rest go; at the end, "This 3.5" handheld's Lookout does not take FILE: write the pack in this folder to it, then do this again." |
| No answer in the middle of a file (eight asked, two seconds each) | "The 3.5" handheld stopped answering at N % of FILE. Check the cable and that it is still running. ... Press the button again to carry on." |
| A file the folder does not serve whole | "FILE could not be fetched whole from this folder. Nothing was sent." |

Each of these ends with how many files are on the card, or "Nothing on the card was changed." A lost answer is not one of them: the same line is sent again (the protocol above), and the page only counts it in its log.

**Stop** ends whatever is waiting within about two seconds, has the 3.5" handheld drop the file that was arriving (`x`), and says so: "Stopped. N files of M are on the card. The part of FILE that was sent has been dropped. Press the button again to carry on." **The next press** on the same port and pack carries on after the files that were finished; a file cut short starts where the 3.5" handheld's count stands if it still holds it, from nothing otherwise. A run that finishes forgets what was done, so the press after that sends everything again.

**Done** reads: "Done: 7 files of lookout-VERSION-card are on the card, each read back and checked by the 3.5" handheld."

Nothing can be read back through the cable, so there is no check afterwards: the 3.5" handheld checks each file's SHA-256 before the file gets its name.
