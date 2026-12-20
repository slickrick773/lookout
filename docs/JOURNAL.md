# The journal: windows

Lookout writes one record for every scan pass from every source, with the
account of that pass, to a file of its own on the card. It is cut into
windows. The format, the writer and the strict reader are Skateboard's
(`skateboard/core/journal.h`, and `docs/JOURNAL_READER.md` there for what the
reader accepts); the window policy is here, in `src/window_journal.h`.

A window is bookkeeping and nothing more. It has no scope, no operator and no
meaning to whoever carries the device. Lookout has no sessions.

## What a window is

- It opens at the first pass after the last window closed.
- It closes once it is five minutes old or holds 4,096 passes, whichever comes
  first; the close is written at the next pass.
- **Sealed**: its close record reached the card and everything in it reads
  back consistent. **Unsealed**: it was open when the writing stopped, a power
  cut say. A power cut costs at most the open window.
- Neither is "verified". A sealed window says the checkpoint was written. It
  says nothing about what the radio missed: every pass record ends
  `before=unknown`.

## On the card

`/lookout_journal_NNN.txt`, a new file each start and after each refused
write, beside the match log. One line per record:

    J1,<window>,<sequence>,open,measured,at_ms=<since start>
    J1,<window>,<sequence>,pass,measured,source=<networks|probers|ble>,heard=..,kept=..,over=..,updated=..,added=..,refused=..,balanced=<0|1>,before=unknown
    J1,<window>,<sequence>,close,measured,records=<n>

It carries counts only: no names, no addresses, no identifiers. The match log
is where addresses are, by the owner's choice.

A window's number is a number drawn at start, times ten thousand, plus the
window's place since start. There is no clock or counter that survives a
restart, so two starts can draw the same number; it has not been made unique.

Lines go through a storage owner of their own and are written by the same
task as the match log. The card is synced on the owner's five-second timer,
so a window is safe on the card within about five seconds of its close being
written, not at the instant.

A line that finds no room in the owner's ring is not written and not
numbered, so the journal never has a gap of its own making; the pass is
simply absent and is counted (`no_room` on the `JRNL` serial line).

## Reading it

    make journal-read
    build/read-journal lookout_journal_000.txt lookout_journal_001.txt

Give the files in name order. Without taking the card out: flash a build with
`-DLOOKOUT_DEVICE_LOG_DUMP`, capture its serial output, and
`tools/journal_from_dump.py CAPTURE DIRECTORY` writes the files back out.

## Evidence

**Desk** (`tests/journal_test.cpp`): twelve minutes of passes give two sealed
windows and one unsealed; a stream cut part way through a line leaves the
earlier windows sealed; the pass limit closes a window; lines refused for want
of room leave no gap; and through a storage owner into a card that refuses a
write, the files read as one journal with repeats at the join and nothing
missing.

**Measured**, November 12, 2026, one Waveshare C5 3.5, both scans active,
windows shortened to 30 s by `-DLOOKOUT_JOURNAL_WINDOW_MS=30000`, about two
minutes, then the board was reflashed with a window open:

| | |
| --- | --- |
| Windows on the card | 5: 4 sealed, 1 unsealed (the one open at the reflash) |
| Passes journalled | 63 |
| Torn, rejected, stray records, repeats | none |
| Lines that found no room, card errors | none |
| Bytes in the file | 7,965 |
| Internal memory free, journal and match log both open | 36.7 KB |
| Internal memory, lowest | 31.7 KB |
| Largest free internal block | 20.5 KB |

The journal costs about 14 KB of internal memory against the build before it
(free 50, lowest 45): the card is now mounted from the first pass and a second
file is open.

**Unknown:** a five-minute window on the device (only 30 s windows were run);
a refused write while journalling on the device (the recovery is desk-tested
and the match log's was measured, but not this file's); what a real power cut
leaves, as against a reflash; the cost to frame times of a card write every
second; a full day's file size (about 130 bytes a record, some 10 records a
minute from this room, so of the order of 2 MB a day: an estimate, not
measured).

## The route of a recording

While REC is on, Lookout writes `lookout_track_NNN.gpx` beside the wardriving
file: a GPX 1.1 track with one `trkpt` to a line. A point needs a fix and the
receiver's date. The first position of a recording is a point; after that one
is added each time the board has moved five metres from the last point, at
most one a second. Standing still adds nothing, though a receiver's wander can
pass for movement. Each point carries the UTC time and, when the receiver
reported them, altitude, satellites used and HDOP. A recording with no fix
makes no track file.

The closing line `</trkseg></trk></gpx>` is written when REC stops. A file cut
short by a power loss ends without it. When the next track file is made (the
first point of the next recording), Lookout looks at the track numbered before
it: if it has no closing line, a last line that is not whole is dropped and the
closing line is added. Only a file that begins with the track header is
touched. The serial port gets `TRACK,earlier_file=N`: 0 no such file, 1
already whole, 2 closed now, 3 not a track, 4 the card refused (that is the one
just before; `looked` and `closed` count the walk back from it, which goes on
until a whole track, twelve at most). The first recording after a start, and
the one after a close the card refused, look at the last 32 whatever they find
(`all=1`); `owed=1` says a close was refused and the next recording tries
again. A cut track that no later recording follows, or one more than 32
recordings back, is still open: add the closing line by hand. A
card interruption while powered is recovered in place, as for the wardriving
file. DELETE OLD LOGS leaves tracks alone. On stopping, the serial port gets a
`TRACK` line of counts: points, files, bytes written, records refused for
lack of room and errors. Tracks hold positions, so they stay off this
repository.

## Wi-Fi coverage on the card

Lookout writes a separate numbered `lookout_coverage_NNN.csv` alongside the
window journal. Each row follows a completed Wi-Fi pass, including a failed
pass, with uptime, pass number and whether recording was active. A gap in
pass numbers is missing evidence. The J1 journal format is unchanged.

- `local_records` counts driver records kept locally; -1 means no channel scan succeeded.
- `rows_2g` and `rows_5g` describe combined staged observations. Use
  `published` to tell whether the pass reached the tracker. Repeated APs may recur.
- `nodes_on` and `live_nodes` describe the link at sample time. The cumulative
  node counters count decoded report frames, accepted network observations,
  and pending-table capacity losses. They include repeated observations.
- `fallback_requests_total` counts decisions to schedule a local fallback sweep.
  A requested sweep alone proves neither completion nor channel yield.
- `feed_over_total` counts sightings that found the pending phone batch full. Of those,
  `feed_over_new_total` are networks new to the phone that were turned away (every waiting
  network being new to it too) and `feed_replaced_total` are new ones that took the place
  of a network the phone had had; the rest were repeats, turned away. Before 2026-12-08
  every such sighting was turned away, new or not, and the two columns are absent.
  Phone receipt and per-node driver yield are unknown from these counters.
- `internal_free` and `internal_low` are the chip's own memory now and its lowest since the
  start, as the framework adds them up: its regions' lows, each at its own moment. `psram_free`
  and `psram_low` are the external memory; the low there is the least seen at a look a second,
  since the framework keeps none for it (its own reading is always nought).
- `phone_dbm` is how loud the phone is at the handheld, read every five seconds, nought while
  not known; `phone_interval` the link's interval in units of 1.25 ms; `phone_held_total` the
  passes left for the next for want of memory, and `phone_retries_total` the lines the radio
  refused that were sent again. These eight columns came on 2026-12-15; older files lack them.
- `spectrum_open` and `radar_open` are 1 when that page was open at the end of the pass. SPECTRUM
  takes the radio between passes and RADAR the readings, so a thin pass can be told from a page
  being watched. These two columns came on 2026-12-18; older files lack them.

Counter differences apply within a boot. Older builds could rotate files on
recovery. The coverage writer now resumes the same numbered file after a
powered interruption. A reboot starts a new file and resets the counters. DELETE OLD LOGS includes closed
coverage logs. No identifiers, signal names or positions are written here.

Recording builds with in-place CSV recovery append three boot-cumulative
columns after `recording`. Older coverage files end at `recording`.

- `rec_errors_total` counts write, sync and reopen failures reported to the recording owner.
- `rec_restarts_total` counts successful recording-writer recoveries.
- `rec_dropped_rows_total` counts complete recording rows refused by the RAM queue.
- `rec_fault_stage`, `rec_fault_errno`, `rec_fault_offset` and `rec_fault_ms`
  describe the first failure of the recorder's latest interruption: which step
  refused, the system error number (0 when none applies), the file offset and
  the uptime. All four are 0 before any failure. Failed retries of the same
  interruption do not replace them. Files from older builds end at
  `rec_dropped_rows_total`.
- The phone feed is populated even with Phone Bridge off. Its capacity refusals
  do not measure recording loss. None of these counters measures unseen RF.
- `gps_heard`, `gps_fix`, `gps_dated`, `gps_used` and `gps_in_view` are the
  GPS at the end of the pass: whether the receiver is heard, has a fix, has the
  date (a sighting row needs a fix and the date), satellites used in the fix
  and seen in the sky. A pass with `recording` 1 and `gps_fix` 0 wrote no
  sighting rows. Counts only, no position. Files from older builds end at
  `feed_stale_total`.

During a powered retry the recorder checks its last synced prefix, compares
the surviving tail with the pending bytes, then appends the remainder. A
missing file, shorter committed prefix, inconsistent contents, or unexpected
tail stalls recovery so existing data is preserved. A new recording waits
until the prior file drains. Unsynced RAM is lost on power-off. Coverage
uses the same recovery path. It retains accepted samples while powered and
while its queue has room. Its serial counters report write/sync/reopen errors,
successful restarts, whole samples refused for lack of room, and the latest
successfully synced offset including the header (`synced_file_bytes`).
The `written` byte count includes replayed writes.
While the card will not mount, the writers share one mount attempt and wait
one, two, four, then five seconds between attempts, so recovery after a card
returns can take up to five seconds longer. Their error counters still rise
about once a second each.
The same serial line carries the first-failure stage and error number for the
coverage writer (`fault_`) and the recorder (`rec_fault_`).

Stages: 1 create, 2 reopen, 3 reopened size out of range, 4 synced prefix
unreadable, 5 synced prefix changed, 6 surviving tail unreadable, 7 surviving
tail differs, 8 position unavailable, 9 write refused, 10 short write,
11 sync refused, 12 card would not mount, 13 file already closed, 14 another
writer on the same card gave it up. For stage 14 the error field holds that
writer's slot instead: 0 match log, 1 journal, 2 recording, 3 coverage, 4
track. The match log and journal unmount the card for every writer when they
cannot open a new file. Since 2026-11-27 the first failed write or sync from
any writer gives the card up for all of them, so on a card loss most writers
record stage 14; the offset field then holds what the first writer met, as
its stage times a thousand plus its error number (10005 is a short write with
error 5). The match log and journal can only report stage 10 with whatever
error number the system left. The serial port gets the same as
`CARD,lost_by=N,stage=S,errno=E,given_up_ms=M`. A stage names the step that refused, not the physical cause.

## The node log

With NODES on, `lookout_nodes_NNN.csv` gets a line for each live radio node
every ten seconds. Totals count from the node's start where the node reports
them and from when this handheld first heard it where the handheld counts
them; the difference between two lines is ten seconds' work.

- `uptime_ms`, `pass`: the handheld's clock and Wi-Fi pass. `node`: the last
  three bytes of the node's address. `live_nodes`: how many were live.
- `age_ms`, `signal_dbm`: its last Hello. `build`: its firmware's number.
- `asked_channels`, `applied_channels`, `dwell_ms`, `active`, `as_asked`: the
  plan sent to it and the plan it reports; `as_asked` is 1 only when the
  channels, the stay and the mode all match (it needs build 5).
- `up_s`, `sweeps_total`, `sent_total`, `gave_up_total`: from its Hello.
- `detailed` and, when 1, `queue`, `queue_most`, `dropped_total`,
  `delivered_total`, `retries_total`: from its Detail.
- `frames_total`, `rows_total`: report frames and networks received from it.
  `rows_new_total`: networks for which nothing was waiting under that address.
  `rows_repeat_total`: networks for which one already was, from this node or
  another, since the last pass took them. `rows_no_room_total`: the waiting
  list was full. `restarts_seen`: restarts this handheld noticed. `reset` and
  `starts`: from the node's Hello, why it last started (the platform's reset
  number; 1 is power on) and how many times since its power came on.

It holds no names and no addresses but the nodes' own.

## The clients and probes file

`lookout_clients_NNN.csv` gets a line when a Wi-Fi device is first heard
exchanging data with a network (kind `client`) or asking for one (kind
`probe`), and another when the same device is next heard on a different
network or asking for a different name. It is written whenever a card is in,
recording or not. It carries raw addresses, as the match log does.

- `uptime_ms`: the handheld's clock. `kind`: `client` or `probe`.
- `address`: the device. `random`: 1 when the address is made up, which names
  no maker.
- `network`: for a client, the access point's address. Empty for a probe.
- `asked`: for a probe, the name asked for, in quotes; `""` is any network.
  Empty for a client.
- `signal_dbm`: for a client, the device's own signal once it has been heard
  sending; until then the access point's.
- `channel`: where a client was heard. Empty for a probe.
- `times_seen`: passes that heard it so far.
- `latitude`, `longitude`: empty without a fix.

A probe line does not show the device was ever on the network it asked for.

## The channel log

With NODES on, `lookout_channels_NNN.csv` gets a line for each channel of each
live node's plan every ten seconds: what that node did on that channel in those
ten seconds. A node build before 6 does not say how long it listened or what it
counted, and its lines carry only `networks`.

- `uptime_ms`: the handheld's clock. `node`: the last three bytes of the node's
  address. `live_nodes`: how many were live.
- `channel`: one channel of the plan the handheld last sent the node.
- `listened_ms`: how long the node says it was on the channel. Nought: it was
  asked for the channel and did not listen there in the ten seconds (with one
  node and all the channels, a sweep is longer than ten seconds, and some
  channels read nought each time for that reason alone).
- `frames`: management and data frames the node's radio handed over there.
- `strongest_dbm`: the strongest of them; empty when there were none.
- `networks`: networks the node handed over that it heard on the channel,
  counted each time it hands one over.
- `scan_attempts_total`, `zero_ap_scans_total`, `aps_returned_total` are the latest
  build-7 node snapshot received in this interval for the requested channel. All three
  count since node boot. An unsuccessful driver call counts as an attempt. Only a
  successful scan returning no records counts as empty. AP records count before
  deduplication, up to the existing 32 records per call. Older logs lack these columns.
  Blank fields mean no snapshot arrived. Compare consecutive snapshots from the same
  node and boot to get a delta (unsigned 32-bit wrap).

Time listened with no frames is a channel the node heard nothing on. No time
listened is a channel it did not get to, or could not scan.

The serial port gets one line a node with the same ten seconds as counts:
`CHAN,node=...,asked=,not_listened=,no_frames=,no_frames_5g=,networks_2g=,networks_5g=`.

