# Sending recordings

Lookout sends its wardriving recordings (`lookout_wardrive_NNN.csv`) to WarDrift, WiGLE and WDG Wars from the FILES page. Nothing is sent by itself. This page is how to use it.

## The keys file

A plain text file named `lookout_upload.cfg` in the card's top folder, written on a computer or on the 3.5" handheld (below). One `name=value` on each line; a line starting `#` is a comment.

```
wifi_name=
wifi_password=
wardrift_key=
wigle_name=
wigle_token=
wdgwars_key=
```

- `wardrift_key` is the character key from WarDrift.
- `wigle_name` and `wigle_token` are the API Name and API Token from the WiGLE account page, not the login.
- `wdgwars_key` is the API key made in the WDG Wars profile.
- A service whose lines are missing is skipped.
- The file is read at each run and never copied off the card. Its values go nowhere but to the network join and to the service they belong to, over a connection whose certificate is checked. The serial port says only which keys are present.
- FILES does not list the keys file or the marks files.

<a id="on-the-handheld"></a>

### On the 3.5" handheld

UPLOAD, WI-FI + KEYS shows each field as SET, NOT SET or NEW, never its value, and what the card said (CARD).

- **WI-FI** lists the networks heard now, each name once, strongest first, with OPEN or LOCKED; TYPE A NAME for a hidden one. An open network sets the password to none; a locked one goes on to the password.
- **PASSWORD, WARDRIFT KEY, WIGLE NAME, WIGLE TOKEN, WDGWARS KEY** open the keyboard, whose `#+` key gives every printable symbol. OK with nothing typed leaves the field as it was.
- **SAVE** changes only the fields typed and keeps every other line of the file. The new file is written whole to `lookout_upload.tmp` and read back; then the old one steps aside to `lookout_upload.old`, the new one takes its name and the old one is removed. If power goes part way, the keys are still on the card whole under one of those names, and SEND and the next SAVE find them.
- OK on the keyboard does not save; SAVE does. Leaving with something not saved, by the back arrow, the bar, a header symbol or a notice, asks first: SAVE writes the file and stays on the page for the card's answer, DISCARD drops what was typed and goes on, and the back arrow stays. Letters typed and not OK'd are asked about too, by the keyboard's own back arrow as well: GO BACK or DISCARD.
- What was typed is wiped once saved and when the page is left. Nothing is kept in the board's own flash. The serial port prints `UPLOADS,keys_read|keys_saved=<result>,fields=<n>,bytes=<n>` only.

## Sending

- **One drive:** FILES, DRIVES, tap the drive, SEND.
- **Several drives:** FILES, DRIVES, SELECT, tick each one (up to 32), SEND. SEND is there once something is ticked. One run for all of them.
- **One recording kept outside the drives' folders:** FILES, tap the recording, SEND. It asks, naming the file. All three go to every service that has a key and has not had it.
- **All that are due:** UPLOAD (SETTINGS, or the third tab of FILES: the same page), SEND ALL. It asks, saying how many recordings. These go to all three services. WDG Wars joined last, so the first SEND ALL sends it every recording on the card it has not had.
- Stop a recording first; the page says so if one is on.

The 3.5" handheld then restarts with its scanning, Bluetooth and node link off, joins the network, sends, and restarts into Lookout with the result on UPLOAD (`n OF m SENT`). It counts drives, not sends to each service: one drive goes to every service it is owed to before the next begins, and is sent when all of them have it. A drive one of them refused, or that is still owed, is not in the first number; the services' own lines say which. The detector is off for the length of the run. CANCEL on the page ends a run; what was already sent stays marked. A run ends by itself when fifteen minutes bring what is in hand (one piece of a long recording, its packing, or the reading through) no tenth further.

The percent is of the whole recording for the service named, over all its pieces, and does not go back when a piece is tried again. For WiGLE the packing is the first half of each piece and the sending the second.

The restart is for memory: with Lookout running there is not enough internal memory for a secure connection.

## What counts as due

Every closed recording that a service has no mark for: each drive in `Lookout/Drives`, and older recordings in the card's top folder. **SEND ALL sends every one of them.** To keep a drive private, send only the drives you pick, or take its folder out of `Lookout/Drives` first, on a computer.

Each recording has a marks file beside it, `lookout_wardrive_NNN.upl`, with a line for each thing a service answered for good:

```
wardrift 126549 1/1 sent
wigle 126549 1/1 sent
wdgwars 126549 1/1 sent
```

service, the recording's size when it was sent, which part of how many, and what came of it (`sent`, or `refused` with the HTTP status). The size ties the mark to the file. A refusal is not tried again by itself; a failed connection leaves no mark and the recording stays due. If the card will not give a recording's marks whole, that recording is left for another run, and not sent as if it had none. Deleting a recording on the board deletes its marks.

## Long recordings

A recording over 10 MiB goes to every service in the same pieces, each the two opening lines and then whole rows, at most 10 MiB and 199,000 rows. They are named `lookout_wardrive_NNN_part1.csv` and so on, and each has its own mark (`wigle 52000000 2/5 sent`). The cut depends only on the recording, so a run that ends part way leaves the other pieces for the next one: the same bytes, the same names, and none that was had. A piece a service refuses for good marks the recording REFUSED there, and the pieces after it are not sent.

- The recording is read through to find the cuts once in a run, for all the services.
- For WiGLE the board tries to pack each piece by itself, and gives its room back before the next. A piece that will not pack goes as it is.
- A recording sent whole before (`1/1 sent`), or refused whole, keeps its mark and is not sent again in pieces.
- At most 32 pieces, about 335 MB. A longer recording is not sent, and counts as REFUSED.
- A damaged recording, with a stretch longer than a piece and no line end in it, cannot be cut. It goes whole, as before there were pieces, to WiGLE and (under 30 MB) to WDG Wars. WarDrift takes no file that long: it stays due there.
- Recordings over 30 MB, which WDG Wars was not sent before, are now due there: the next SEND ALL sends them.
- The 4.3" handheld goes back to its nodes between two pieces when what is left of its ten minutes on the network may not be enough for the next, and then goes on.

## The UPLOAD page

One page, from SETTINGS or from FILES; its back arrow leads to where it was opened. A row for each service says how it stands (`n DUE`, `UP TO DATE`, `NO KEY`, `n REFUSED`, or `STOPPED` when the last run stopped asking that service: a wrong key, or the day's allowance used), with the figures in small under it. A service SEND ALL leaves out (`inSendAll` in `src/upload_plan.h`; none now) shows how many it has had, and NOT IN SEND ALL. Tapping NO KEY opens that key's keyboard; for WiGLE, which needs a name and a token, WI-FI + KEYS.

WI-FI + KEYS is the last row: SET UP while no network is chosen, CHECK IT after a run that could not join. The line at the bottom says what a run is doing, or how the last one ended. What is due is counted each time the page is opened and after WI-FI + KEYS, but not while a recording is on.

## Limits that come from the services

- WarDrift (its API document, revision 3): 10 MiB and 200,000 records in one body, so a longer recording goes in pieces (above); 256 MiB a day for an account; no credit for observations older than 72 hours, though they are still archived.
- WiGLE (`api.wigle.net/swagger.json`): 180 MiB a file, and files may come in a zip: each recording, or each piece of a long one, goes as one when the board can pack it, and plain when it cannot. Commercial use of the data is not offered (`donate` is left out).
- WDG Wars (its public pages; the full description is behind its login): 30 MB a file, the lower of the two limits those pages give, and three times a piece. 500 files or 20 GB in 12 hours; over 500,000 new networks in 24 hours the rest are passed over without an error. A file with times in the future or that cannot be read is refused. A 202 (taken in, waiting its turn, which is what the first real one got) counts as sent unless the answer says otherwise; what the service's queue then makes of it is not asked for, so look at the profile there. A 200 counts only if its answer says `ok` or `success` is true: any other leaves the recording unmarked, so it can be sent again.

## Speed

One connection has at most 5.7 KB on its way at a time (the framework's send buffer, fixed when it was built), so the far service is the slow one: in one run WiGLE took 56 KB/s, WarDrift 212 and WDG Wars 242, on the same network. So WiGLE gets a zip, and the radio does not doze during a run. WarDrift answers only when it has gone through the file (15 s for 0.9 MB); the page says WAITING.

Measured on the 3.5" handheld before there were pieces, on recordings that went as one zip: 2.6 MB packed to 0.43 MB in 6.3 s and sent in 8.5 s; 5.4 MB packed to 0.89 MB in 12.4 s. So about six to one, and about 50 KB/s of packed bytes on the way.

The room for a packed body is about 3 MB, some 18 MB of recording at that ratio. A longer recording used to fail to fit after the time to pack it was spent, and went unpacked: 50 MB at 56 KB/s is about 15 minutes. A piece, at most 10 MiB, should fit; a 3.5" handheld has packed 8.9 MB to 1.2 MB.

**Estimate for the 3.5" handheld, from its figures above and not measured:** 50 MB to WiGLE in about 5 minutes, two of packing and three of sending.

**The 4.3" handheld packs onto its card.** With everything running it has too little memory in one piece: two recordings for WiGLE went unpacked, one of 7.6 MB in 138 s. It packs into a file at the card's top now, `lookout_send.tmp`, reads it back, sends it and removes it. Measured on one board with nothing sent: pieces of 10 MB came to about 1.1 MB in 4.3 to 4.8 s each, read back and compared.

One long recording has gone from a 4.3" handheld to WarDrift in pieces. WiGLE and WDG Wars have taken none in pieces yet.

## Serial

Lines begin `UPLOAD,`: counts, HTTP statuses, file numbers, memory and times only. Opening the board's USB serial port restarts it, which ends a run in progress.

## Bench

`lookout_upload_bench` makes one SEND by itself half a minute after power-up and closes each connection as soon as it is made: nothing is sent. WDG Wars' connection is tried once in that run, if its key is there and a recording is unsent to it.

`make wdgwars-mock-test` sends made-up recordings to a server on the same computer with the request the board builds, and checks what arrives and how each answer is read.
