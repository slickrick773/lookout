# Recon pages

`examples/common/recon_app.h` lays out the Wi-Fi and BLE recon pages of a
handheld with Skateboard screens and binds them to mock data. It is a
scaffold: the layouts, the navigation and the data binding are real; the data
is made up and the radio calls are empty.

| Page | Screen | Shows |
| --- | --- | --- |
| NETWORKS | scrolling `ListScreen` under two buttons: SORT steps through SIGNAL, NAME and CH (channel); FIND opens the keyboard | name, security, channel, signal; open networks marked |
| a network | tabs INFO (`DetailScreen`), CLIENTS (`ListScreen`), SIGNAL (`LineHistoryScreen`) | eleven fields, its clients, signal history |
| CLIENTS | scrolling list; SORT steps through SIGNAL and RECENT; a row opens detail | address, network, seconds since heard, signal |
| PROBES | scrolling list; SORT steps through SIGNAL, RECENT and NAME; a row opens detail | name asked for, maker, seconds, signal |
| CHANNELS | `BarChartScreen`, tabs 2.4 GHz and 5 GHz | percent busy per channel |
| WATERFALL | `WaterfallScreen` | 2.4 GHz activity over time, newest at the top |
| RADAR | `RadarScreen` | the listed networks by strength; says it is not directional |
| CAPTURE | `DashboardScreen` with START / STOP in the footer; a view of the recorder job, which keeps recording when the page is closed | state, packets, size, time, channel, file |
| WIFI FILTER | `SettingsListScreen` | band, security, hidden networks, how many pass |
| DEVICES | scrolling list; SORT steps through SIGNAL, NAME and RECENT; FIND opens the keyboard | name, type, signal |
| a device | tabs INFO and SIGNAL | nine fields, signal history |
| BLE FILTER | `SettingsListScreen` | named only, minimum signal, how many pass |
| HISTORY | `LineHistoryScreen` | signal history of the last device opened |

The filters are applied: WIFI FILTER narrows NETWORKS and RADAR, BLE FILTER
narrows DEVICES. The lists carry buttons rather than tabs, because
they act on one list instead of switching pages. SORT shows the order in force
and each tap steps to the next. FIND on NETWORKS and DEVICES opens the
on-screen keyboard; the typed text filters the list by name
(case-insensitive substring). While a search is in force the button shows it,
highlighted, and a tap on it clears the search. On a screen narrower than 400 pixels a list row has room for
one middle column, so it shows whichever one the list is sorted by.

## Mock data: `recon_data.h`

Static tables of twelve networks, ten clients, eight probes and twelve BLE
devices, with made-up names, makers and locally administered addresses.
`signalNow`, `secondsSince` and `busy` make the readings wander every two
seconds so the pages have something to redraw. A product replaces the tables
with what its radios report and keeps the pages.

NETWORKS, the network detail and the WIFI FILTER count do not read the static
table. They read a table of up to 512 networks that a mock scanner publishes,
from its own task on the board; its first twelve rows are the mock networks.
See long lists and live tables.

## NETWORKS from the air: `network_tracker.h`

`NetworkTracker` keeps the networks table from what a radio heard. A scanner
hands it one pass at a time, every network heard in that pass; it gives each
new network an id that is never used again, counts how often each was heard,
ages the ones that were not, makes room when the table is full
(`recon::rowToDrop`, pinned rows stay) and publishes the table once per pass.
It knows no radio, so `tests/tracker_test.cpp` drives it at the desk. A row
from it has no maker: VENDOR reads UNKNOWN.

On the board, `scan_ws_c5_35` builds the handheld with a task that scans
every channel of both bands and hands each pass to the tracker. Since November
12, 2026 the scan is active, at the owner's choice: on each channel it sends a
probe request and listens up to 60 ms for answers, as a phone looking for
networks does, so the board transmits and can be seen doing it; it joins
nothing. On channels where sending is not allowed (the radar channels of
5 GHz) it only listens, 110 ms each. `-DSKATEBOARD_WIFI_SCAN_ACTIVE=0` makes
the whole scan passive again, 110 ms a channel. The figures below were taken
with the passive scan. With both scans active, a Wi-Fi pass took 9.1 to 9.7 s
and heard 76 to 87 networks, against 9.75 s and 73 to 79 passive.

The scan is started through the driver (`esp_wifi_scan_start`), not
`WiFi.scanNetworks()`: the framework's call cannot set the listen-only time,
and left at the driver's 360 ms an active pass took 21 to 22 s. `LookoutApp` takes
the tracker's table in place of the mock scanner's. The task prints one `SCAN`
line per pass with counts only; no names or addresses go to the serial port.

Measured November 12, 2026, one Waveshare C5 3.5, indoors, 24 passes over two
minutes, the screen left on the home page:

| | |
| --- | --- |
| One pass, both bands | 4.66 s |
| Heard per pass | 66 to 83, about half on each band |
| Listed after two minutes | 107 |
| Passes lost for want of a bank | 0 |
| Internal memory free, before the first pass | 143.6 KB |
| Internal memory free, scanning | 136.9 KB, lowest 125.4 KB |
| Tracker and its three banks, in external memory | 65.6 KB |
| Scan task stack left, of 6 KB | 4.3 KB |

The owner then opened NETWORKS on that board and reported that it works,
without reporting page by page.

Frame times on NETWORKS, same board and day, the page repainted as fast as it
would go (a whole frame, then one drag step), 32-row strips, 102 networks
listed:

| | Frames | Whole frame | Worst | Drag step | Worst |
| --- | --- | --- | --- | --- | --- |
| Scan paused, 20 s | 108 | 106.8 ms | 107.2 ms | 78.8 ms | 79.0 ms |
| Scanning, 60 s | 318 | 108.6 ms | 117.2 ms | 80.0 ms | 86.6 ms |

Scanning costs about 2 ms a frame and at worst 10 ms; no frame passed 150 ms.
Internal memory was 126 KB free with both running, lowest 125.4 KB. Run it
with `PLATFORMIO_BUILD_FLAGS="-DSKATEBOARD_DEVICE_SCAN_BENCH" pio run -e
scan_ws_c5_35`; it prints `SCANBENCH` lines and then carries on as the normal
build. Before the first pass, with the list empty, a frame was 82.7 ms: the
rows cost far more than the radio does.

Not measured or not done: time from a touch to its response while scanning,
a full table from the air, BLE, a second board, portrait.
Width is 20 or 40 MHz only; wider is not told apart. CLIENTS, PROBES and the
BLE pages are still the mock tables. Nothing is written to the card.

### The watchlist

A product gives the tracker a `recon::Watchlist`: makers to look out for, each
the first three bytes of an address and a label. A listed network whose
address matches is marked on its row (`watch`) and numbered in the order
matches were made (`hit`). In the handheld the row is drawn in the danger
colour with the label in place of its security, its page gains a WATCH field,
and a new match can raise a notice. Tapping the match notice opens its alert
detail while the match is still retained. With a table of its own the handheld does not post
the mock alert. A made-up (randomised) address carries no maker and is never
matched.

An entry's `bits` says how much of its prefix counts: 24 for a maker's whole
block, 28 or 36 for a part of one; when two entries fit, the longer wins. Its
tier says what a match means. An alert entry (a maker whose products are
surveillance only) marks the row in the danger colour and raises the notice.
A corroborating entry (a dual-use maker) marks the row in the warning colour
and raises nothing.

The board build's list is `firmware/ws_c5_35/src/watchlist_data.h`, generated
by `tools/watchlist_from_csv.py` from the vetted `surveillance-oui.csv`
(kept outside this repository) plus `data/watchlist_supplement.csv`.
Regenerate with `--alert Samsara --supplement data/watchlist_supplement.csv`. The owner selected
Samsara HIGH on 2026-11-17. Cradlepoint, AirLink, Peplink and Inseego alerted until 2026-12-13, when
they were ruled marked only: they mark the row and are logged, and are not raised.
The result has 45 alert and 162 corroborating entries: 207 prefixes. Skateboard numbers a match
in two bytes since b424cf5, so prefixes, Bluetooth entries and names together
may pass 255 (274 on 2026-12-08, 277 since 2026-12-10, and the bench's two spares). A `drop` row in
the supplement takes a prefix of the vetted file out of the list. All three Samsara allocations are HIGH,
including the supplemental IEEE MA-M allocation `C0:D3:91:E0/28`. Lytx's
supplemental `50:DF:95/24` allocation retains its corroborating tier. These
maker matches do not establish a particular camera model.
A row an alert entry raised at once alerts again when it is heard after two
minutes unheard (`LOOKOUT_ALERT_AGAIN_MINUTES`), for a second pass by the same
car; desk-tested, unknown on a board.
Of that list its one unverified entry is left out. The prefixes and
maker names are facts from public registries; no code came with them.

November 12, 2026, one board at a desk: against about 105 networks and 54 BLE
devices the 80 entries matched nothing, so no false alarm there, and no true
match has been seen either. `-DSKATEBOARD_WATCH_TEST` adds the strongest
network's maker as TEST after the third pass; an earlier run of it marked 17
networks, and the owner checked the notice, the held notice, the marked rows
and the WATCH field and reported that it works. Desk:
`tests/tracker_test.cpp` covers the mark, the numbering, one notice per alert
match, none for a corroborating one, the longer block winning, and the held
notice opening NETWORKS.

### ALERTS, the header and the battery

Given feeds, the handheld's ALERTS section shows real matches and no mock
alert (`AlertsApp::live`): every marked row of both tables, alert entries
(HIGH) before corroborating ones (MED), strongest first, at most twelve. An
alert's page says which radio, which watchlist entry, the level, and how long
since it was first and last heard; ACK is remembered by the
address and ends when the alert is raised again or was away two minutes; HUNT
shows that alert's own level, -95 dBm empty to -45 dBm full. An alert that is
no longer listed reads GONE. The WATCH tab is still a list of names nothing
checks against.

The three header symbols are now one set shared by every page
(`handheld::headerSymbols`). Left alone they are the mock's three green
symbols. `LookoutApp::power` replaces them with what the board reports: the
position symbol grey until there is a fix (nothing reports one yet), the card
symbol once the log has tried the card, and the battery filled and coloured
by its level. There are no figures in the header, at the owner's choice: the
percentage is on the STATUS page's BATTERY card, with the card's state on
STORAGE. The rest of STATUS, CHECKS and LOGS is still mock. At 15 percent or
less on battery it posts one BATTERY LOW notice. The scan build reads the board's
power chip every ten seconds and prints a `PWR` line a minute.

November 12, 2026: on a drive the board went dark after about an
hour and a half on its battery, with the header, then still the mock's,
showing a full green battery. Back on USB for about twenty minutes the power
chip read 15 percent (3.69 V) and charging, so the cell had run flat. The
desk tests cover the alerts list, ACK across a rebuilt list, the shared
header and the notice; none of it has been looked at on the board.

### Entries added outside the vetted list

Samsara and Lytx fleet-camera maker prefixes are in the vetted list and
supplement. Flipper matches its advertised name prefix or serial services
3081/3082/3083 and is HIGH by the owner's 2026-11-17 ruling. Meshtastic and
WardriveESP name matches remain corroborating. Wi-Fi Pineapple already has a
HIGH `Pineapple_` SSID-prefix rule; a renamed management AP may not match.

### Cameras (December 5, 2026)

By the owner's ruling of that day: a dash camera, body camera or action camera
alerts; a fixed home, doorbell or CCTV camera marks its row and is written to
the match log, and no one is told (corroborating).

- By maker's address (`data/watchlist_supplement.csv`, 85 prefixes): dash
  cameras BlackVue, Thinkware, Netradyne, 70mai, DDPAI and Motive, and action
  cameras GoPro and Insta360, as alert entries; 27 fixed-camera makers as
  corroborating ones, Ring, Arlo, Wyze and Blink among them. Each block is in
  the IEEE registry under the maker's name; that says whose radio it is, not
  what the product is.
- By network name (`src/name_watchlist.h`, 12 names): most dash cameras use a
  general Wi-Fi chip, so the name the camera gives its own network is all
  there is. DASH CAM and ACTION CAM, alerts. Default names as commonly
  reported, not from a registry; a renamed camera is not caught.
- By Bluetooth (`src/ble_watchlist.h`, 5 entries): GoPro's registered maker
  number and two services, Insta360's registered maker number, and one
  unregistered number an Insta360 sent on a drive (a field report).

Not covered: Hikvision beyond one block of its 86, Dahua (33 blocks) and EZVIZ
(15), which do not fit the list; and makers too broad to mean a camera
(TP-Link, Amazon, Google, Anker, Ubiquiti, Garmin, Nest). Lytx stays
corroborating, as ruled on November 17. None of these entries has been matched
on a board.

### Trackers and drones

The BLE scan now keeps, for each device, one 16-bit service (the one it
advertises data for, failing that the first it lists) and the two bytes that
follow the maker number. A `BleWatchEntry` can require either. An entry with
`alertAfterMinutes` is for things that matter only if they stay: it marks the
row at once, as a corroborating entry does, and the row becomes an alert once
it has been listed that long and a pass still hears it. The notice then reads
STILL WITH YOU. What makes a row an alert, in the lists, in ALERTS and in the
log, is now the row's own `hit`, not its entry's tier.

Since December 17, 2026 such a row is an alert sooner when it comes along: heard
in three places, each 400 m or more from the others, over five minutes or more
(`src/tag_places.h`). It needs a GPS fix; without one the minutes decide alone. A tag
that changes its address starts again, and a car that keeps pace with you is told too. The
numbers are ours and not yet tried on a ride. The places are kept in memory only.

The board build's entries, ten minutes each for the trackers
(`LOOKOUT_TRACKER_MINUTES`):

| Label | Matches | Standing of the signature |
| --- | --- | --- |
| AIRTAG, FIND MY TAG, AIRPODS | maker 0x004C with the bytes 0x12 0x19 after it, told apart by two bits of the status byte that follows (since December 17, 2026) | Maker registered to Apple; the bytes, a thing away from its owner, are from published research, and the two bits from AirGuard (seemoo-lab) |
| APPLE DEVICE | the same, where the two bits say a phone, tablet or laptop: the row is only marked | The same |
| FIND MY TAG | the same, from a node built before December 17, 2026, which does not pass the bits on | The same |
| TILE | service 0xFEED, 0xFEEC or 0xFD84 | Registered to Tile |
| SMARTTAG | service 0xFD5A or 0xFD59 | Registered to Samsung; that it is the tag is from published research |
| TRACKER | service 0xFCB2 | Registered to Apple; that it is the tracker-alert service is from the published specification |
| FIND HUB TAG | data for service 0xFEAA beginning 0x40 or 0x41, and no maker number (since December 13, 2026) | Google's Find Hub Network accessory specification; beacons use the same service with other first bytes |
| DRONE ID | service 0xFFFA, an alert at once | Registered as ASTM Remote ID |

Registrations checked against the Bluetooth SIG's lists, November 12, 2026.

### Body cameras, camera glasses, gunshot sensors

Added November 13, 2026 (`src/ble_watchlist.h`, which now holds the whole
Bluetooth list). Every line only marks the row; none raises an alert, because
Lookout has not heard any of them from a real device (unknown on a board).
CAM GLASSES since changed: on December 3, 2026 a pair heard on a drive (also
named by another tool at the same minute) only marked the row, and by the
owner's choice it is now a medium alert, told at once, and SMART GLASSES with it.

| Label | Matches | Standing of the signature |
| --- | --- | --- |
| BODY CAM | service 0xFC81, 0xFE6B or 0xFE6C; or maker 0x034D | Registered to Axon Enterprise and to TASER International, its earlier name. The maker sells other equipment too |
| CAM GLASSES | maker 0x0D53 and service 0xFD5F together: HIGH. A name beginning Ray-Ban or Oakley: medium. The service alone marks the row (all since December 17, 2026, by the owner's ruling) | Registered to Luxottica and to Meta Platforms Technologies; that the camera glasses send both is from field reports, and phones with Meta's apps are said to send the service too |
| SMART GLASSES | maker 0x0D53 or 0x10F9: marks the row. Maker 0x03C2 or 0x060C, or service 0xFE45: medium | Registered to Luxottica, Even Realities, Snapchat and Vuzix |
| GUNSHOT SENSOR | service 0x3100, 0x3200, 0x3300, 0x3400 or 0x3500: medium since December 18, 2026 (marked only before) | Field reports only; not registered numbers, so something else may use them |

ADULT TOY, fourteen lines that alert (eleven since December 7, 2026, three of Kiiroo's names
since December 10): the table and its
sources are in `docs/DETECTION_COVERAGE.md`.

Left out on purpose: Meta's general maker numbers (0x01AB, 0x058E), which its
headsets send. Registrations checked against the Bluetooth SIG's lists,
November 13, 2026. Desk: `tests/detector_test.cpp` finds each line by its own
signature and checks the ones left out stay unmatched.

Up to four 16-bit services are read from a device in a pass (design intent,
desk-tested in Skateboard's `tests/core_tracker_test.cpp`; unknown on a
board). The row shows one: the one that matched, else the one it advertises
data for, else the first listed. A fifth or later service is not tried.

Limits, all untested in the field: a tag near its owner is not matched. The
timer cannot tell a tracker travelling with you from one sitting near you at
home, yours included. A tracker that changes its address starts again as a new
row. A full table can drop the row before ten minutes are up. Only drones
that broadcast Remote ID over ordinary Bluetooth are heard, not long-range
Bluetooth or Wi-Fi. At the desk the normal build marked two BLE devices
within 35 s; which entries, the serial port does not say, and neither had
been listed ten minutes when the run ended. The desk test covers each kind of
entry, the ten-minute rule and its notice. **Lowest internal memory in that
run: 14.2 KB**, the least yet.

### Internal memory, and what was taking it

The match log and the BLE entries above took the lowest internal memory seen
down to 14.2 KB. Three things were holding it, none of them the log itself,
and all three are changed (November 12, 2026):

- **The framework's BLE scan class** keeps an object and several strings in
  internal memory for every device heard until the pass ends. The scan now
  asks the Bluetooth host directly (`ble_gap_disc`) and reads each report
  where it lies: name, maker number and the bytes after it, one service.
  Nothing is allocated.
- **A whole-band Wi-Fi scan** leaves every network found in the driver's
  internal memory until the pass ends. The scan now goes a channel at a time
  and takes each channel's few records out at once.
- **Buffers and stacks.** Each pass's sightings are in external memory, the
  card is mounted with room for two open files, not five, and the three task
  stacks are cut to about twice what each was seen to use (4, 4 and 5 KB).

| Internal memory, both scans active | Before | After |
| --- | --- | --- |
| Free, card mounted and the log writing | about 31 KB | 50 to 54 KB |
| Lowest, card mounted and the log writing | 14.2 to 16.5 KB | 46.1 KB |
| Lowest, test mode, dozens of matches logged | 15.8 KB | 40.9 KB (before the stacks were cut) |
| Largest free block | not taken | 32.8 KB |

One board, 100 s runs at a desk. A Wi-Fi pass now takes 10.7 to 11.2 s, about
a second and a half more than the whole-band scan, and hears as many networks
(75 to 97). Stack left: scans about 2 KB each of 4, the log 2.7 KB of 5, the UI
loop 13.6 KB of 16 at rest. The earlier memory figures in this document are
from before these changes.

**BLE addresses were back to front until this change.** The framework hands
an address over last byte first and the scan copied it as it came, so DEVICES
showed addresses reversed and an address entry could never have matched a BLE
device; BLE lines in match files written before this carry reversed addresses.
The scan now puts the maker's bytes first. Entries by maker number, name and
service were not affected.

### Probe requests and Remote ID over Wi-Fi

While the scan is on a channel the board also listens to management frames
there (`SKATEBOARD_WIFI_SNIFF`, on by default in the scan build). Listening
sends nothing. Two things come of it, each handed over once per Wi-Fi pass:

- **Probe requests**: devices asking for networks. They go to a table of
  their own (`ProbeTracker`, the BLE device row with the asked-for network as
  its name). A device with a maker's address is tried against the address
  entries, which is how equipment that joins networks and never is one, a
  body camera or a vehicle router's client, can be heard at all. Any device
  is tried against the network-name entries. A device with a made-up address
  asking for any network says nothing about itself and is not kept. There is
  PROBES shows the table; a marked row is also in ALERTS as WIFI CLIENT, its
  notice opens ALERTS, and it is logged.
- **Drone Remote ID**: a beacon carrying the vendor field FA:0B:BC type 0x0D,
  or a NAN action frame for the Remote ID service. The sender is marked in
  the networks table (`NetworkRow::flags`, `networkRemoteId`), added to it if
  the scan did not list it, and the DRONE ID entry makes it an alert at once.
  The constants are those of the Open Drone ID reference code, read November
  12, 2026.

One board at a desk at night, 100 s: 1 to 12 probe requests heard a pass, 1 to
6 devices kept, none on the watchlist, no drone. Memory and the pass time did
not change (lowest internal memory 45.9 KB; a pass 10.7 to 11.2 s); the scan
heard 62 to 78 networks a pass against 75 to 97 before, which may be the hour
or may be the listening, and has not been run down. Not seen at all: a marked
probe, a drone by either route. The desk test covers the flag, both ways a
probe can match, and the made-up address that must not match by address.

### The alerts list says why

A row in ALERTS, the alert's title and the hunt meter name the watchlist entry
that matched, FIND MY TAG or CRADLEPOINT, since most of what is caught has no
name of its own; the alert's page gives the thing's own name under NAME.

### DIM AFTER

The setting now acts on the board: after that long without a touch the
backlight goes to 4 percent (`BacklightPolicy`). A touch brings it back and
does nothing else; a new notice brings it back too. It starts at one minute.
What it saves has not been measured: the power chip reports no current.

### Nothing mock in the scan build

Given feeds, the handheld shows only what has something real behind it
(November 12, 2026, at the owner's request after mock rows were twice taken
for readings):

- **Home** has five sections: WIFI, BLE, ALERTS, SETTINGS, STATUS. The
  sections that showed only mock data (WARDRIVE, ZIGBEE, FILES and the ACTIVE
  tab of WIFI and BLE) were removed from the source the same day.
- **WIFI** offers NETWORKS, PROBES, CHANNELS, WATERFALL, RADAR and FILTER.
  PROBES lists the devices heard asking for networks (those with a maker's
  address, and those asking for a network by name): the network asked for,
  PUBLIC or RANDOM or the watchlist's word, seconds since, level; a row opens
  that device. CHANNELS counts the networks heard on each channel in the last
  half minute. WATERFALL adds a row of those counts for each new table, eight
  networks on a channel being full. RADAR shows the twelve strongest networks
  that pass the filter. CLIENTS and CAPTURE are left out, and a network's page
  has no CLIENTS tab: nothing hears which device is on which network.
- **ALERTS** has no WATCH tab.
- **STATUS** shows the battery, the card, internal memory free, time since
  start, and how many networks and BLE devices are listed. CHECKS shows the
  passes each scan has finished, the probers listed, the card, the battery,
  and that no GPS is fitted. There is no LOGS tab.
- **The battery symbol** is coloured by its level alone. Charging used to
  draw it in the theme's accent colour, which is red: a full battery on
  charge looked like an empty one.

Still not real in that build: the signal figures on RADAR have no bearing (it
says so), DIM AFTER's saving is unmeasured, and SETTINGS' sound values are
stored and nothing plays. The reference handheld without feeds is unchanged:
every section, all mock.

### Network names

A `recon::NameWatchEntry` matches a network by how its name begins, capitals
or not. It is tried when the address names no maker on the list, which is the
case for a device that makes its address up, and again if a hidden name turns
up later. The board build has one, "Flock", from field reports and not checked
by us, so it is a corroborating entry: it marks the row and raises nothing.
Probe requests, the other way to catch a made-up address, are not listened
for: the scan only hears access points.

### The match log

`TableTracker::onMarked` calls back once for each row as it is marked. The
board build (`-DSKATEBOARD_MATCH_LOG`, on in `scan_ws_c5_35`) writes each as a
line of text to the card through the storage owner:
`ms,radio,list,tier,address,name,channel_or_maker,dbm`, in
`/skateboard_matches_NNN.csv`, a new file each start. Commas, quotes and
control characters in a name are written as `_`. The card is not mounted and
no file is made until there is a first line. Both scan tasks log, taking
turns at the owner. `LOG` lines on the serial port give counts only.

November 12, 2026, one board, test mode: 49 matches from both radios made 49
lines; 2,466 bytes reached one file with none dropped. Read back later
through the dump (below), every record in it was well formed. **The log costs internal memory.** With the log task waiting and no card
mounted, internal memory was about 41 KB free and 23.0 KB at its lowest,
against 52 to 58 KB and about 38 KB without the log. With the card mounted and
lines being written the lowest seen was 15.8 KB. That is the least headroom
measured in any build; where it goes (the task's 6 KB stack, the card
library, the file system) has not been taken apart.

`-DSKATEBOARD_DEVICE_LOG_DUMP` prints every match file on the card to the
serial port at start and then carries on, for reading a log without taking
the card out. The lines carry addresses and names: a bench build, on a private
machine.

**First drive, November 12, 2026.** One board on its battery, both scans
active, the 80 vetted entries and the "Flock" name entry, about two hours in a
car. The log, read back through the dump: one file, eight records, all well
formed, the last 109 minutes after power-on, which is how long the battery
is known to have lasted. All eight were corroborating matches on Wi-Fi: five
CradlePoint and three AirLink vehicle routers, eight different addresses, at
-85 to -96 dBm. No alert entry matched, nothing matched on BLE, and no name
matched. Whether any plate reader was in range is not known; a
phone app flagged fleet cameras and hobby gear on the same drive, none of
which was on this list at the time.

### SIGNAL from what was measured

With a real scanner's tables (`ReconApp::measuredHistory`, set by the handheld
when it is given feeds) the SIGNAL tab of an open network or device draws the
levels the scanner reported while the page has been open: one for each new
table, a gap where a table came without it, the last 32. It starts empty when
the page opens; nothing is kept for rows that are not open. A Wi-Fi point is
about 9.5 s apart, a BLE one about 3.2 s.

### Frames with both scans active

Same bench as above, November 12, 2026, about 109 networks listed, both scans
active: a whole frame 106.9 ms (worst 116.0), a drag step 80.2 ms (worst
89.0), over 60 s; with the Wi-Fi scan paused 106.9 ms (worst 120.4). No frame
passed 150 ms.

### BLE entries

Most BLE devices advertise under a random address, which no address entry can
match. A `recon::BleWatchEntry` matches instead on the maker number in the
advertisement, on how the advertised name begins (as written, capitals and
all), or on both together. A device with a public address is tried by its
address first. A name that arrives in a later advertisement is tried then.
`tests/tracker_test.cpp` covers each case.

The board build ships no BLE entry. The one candidate from community lists,
maker number 0x09C8, is registered with the Bluetooth SIG to another company
name (checked November 12, 2026), so it is evidence from the field at best and
was left out. With `-DSKATEBOARD_WATCH_TEST` the board lists the maker number
of the strongest device that advertises one, as TEST, after the third BLE
pass: on one board the fourth pass marked 20 devices. Names mostly travel in the reply to a scan
request, so name entries depend on the scan being active (see below).

## DEVICES from the air: `device_tracker.h`

The tracker is one template (`TableTracker`) over the kind of thing tracked;
`DeviceTracker` is it over `recon::DeviceRow`, 256 rows. Given a devices table,
`ReconApp` shows it in DEVICES in place of the mock devices, on the same plan
as NETWORKS: a lease, an order rebuilt only when something changed, only the
visible rows built, a device opened by id and pinned while its page is open,
GONE when the scanner drops it. A row shows the name or UNNAMED, PUBLIC or
RANDOM, seconds since last heard and the level; its page adds the maker
number from the advertisement. A random address names no maker, so the
watchlist is never tried against one. `LookoutApp` takes both tables and the
watchlist in one `LookoutFeeds`.

On the board, `scan_ws_c5_35` also runs a BLE scan in a task of its own, 3 s a
pass. Since November 12, 2026 it is an active scan, at the owner's choice: it
asks each advertiser for its scan response, where most names are, so the
board transmits and can be seen doing it; it connects to nothing. Passive, a
pass heard 0 to 6 names among about 35 advertisers; active, 5 to 14, with
memory and the Wi-Fi pass unchanged. `-DSKATEBOARD_BLE_SCAN_ACTIVE=0` makes it
receive-only again. The figures below were
taken with the passive scan, listening half the time (80 ms in every 160),
as it then did. Prints one `BLE` line per pass, counts only.

Since November 13, 2026 it listens the whole interval
(`LOOKOUT_BLE_SCAN_WINDOW`, 256). Measured that day on one Waveshare C5 3.5 at
a desk with `-DLOOKOUT_BLE_BENCH`, which counts every advertisement and not
one for each device, in 3 s passes:

| Listening | Wi-Fi sweep | Advertisements a pass | Devices a pass |
| --- | --- | --- | --- |
| half | running | 92 and 96 (two runs) | 19 and 17 |
| whole | running | 179 and 178 | 23 and 21 |
| half | stopped | 151 | 23 |
| whole | stopped | 300 | 26 |

What the sweep paid for it, 18 and 17 sweeps compared: 47 networks a pass
against 53, and 3.3 probing devices kept against 4.9. So beside the sweep the
scan still hears about six tenths of what the radio could with the sweep
stopped. Unknown: any of this on the move, and whether it is enough to catch
a body camera in a pass by a car; the drive of November 13 caught none.

Measured November 12, 2026, one Waveshare C5 3.5, indoors, both scans running:

| | Wi-Fi scan alone | Wi-Fi and BLE |
| --- | --- | --- |
| Wi-Fi pass, both bands | 4.66 s | 9.75 s |
| Networks heard per pass | 66 to 83 | 73 to 79 |
| BLE advertisers heard per 3 s pass | | 22 to 49, about six in ten under a random address |
| BLE devices listed after 75 s | | 48 |
| Internal memory free | 136.9 KB | 55 to 62 KB |
| Internal memory, lowest | 125.4 KB | 39.9 KB |
| Frame on NETWORKS, about 100 listed | 108.6 ms, worst 117.2 | 111.7 ms, worst 124.6 |
| Drag step | 80.0 ms, worst 86.6 | 83.6 ms, worst 90.2 |

BLE costs about 80 KB of internal memory, most of it when the stack starts,
and doubles the time a Wi-Fi pass takes; it costs a frame about 3 ms. No pass
was lost and no frame passed 150 ms. The device tracker and its banks are
32.9 KB in external memory.

The owner then opened DEVICES on that board and reported that it works,
without reporting page by page.

Not measured or not done for BLE: frame times on DEVICES itself, a full table,
what 40 KB of headroom means once the card and a logger are also running,
and device type and services (the mock pages show them; the live page does
not).

## Radio stubs: `hal_wifi.h`, `hal_ble.h`

`hal_wifi::Radio` (`scan`, `bands`, `survey`, `capture`) and `hal_ble::Radio`
(`scan`, `minimumSignal`) are classes whose methods do nothing. The pages call
them at the moments a real radio would need telling: `open()` starts the scan
or survey its page needs, `close()` stops what `open()` started, START / STOP
on CAPTURE calls `capture`, and the filters call `bands` and `minimumSignal`.
A product derives from them. Without that, nothing is received or sent.

## Evidence and limits

- Host: `tests/recon_test.cpp` drives every page through the run loop in both
  orientations with no label cut off, and checks the table ordering, each sort
  header, drag scrolling, the network and device detail tabs, both filters
  (against the tables), the capture counters, hosted mode, and, with counting
  radios, that every call the pages make is the one expected and that
  `close()` balances `open()`.
- Lookout's shell (`src/lookout_app.h`) hosts these pages under WIFI and BLE.
- Board, November 11, 2026: these pages ran inside the handheld on one
  Waveshare C5 3.5 in landscape and the owner reported that it works, without
  reporting page by page. Portrait was not flashed.
- A full address is seventeen characters and is drawn below body size on the
  narrow screen.
- Search is by name only. To change a search, clear it and type a new one.
- The waterfall covers 2.4 GHz only: the screen holds 24 columns by 16 rows.
- Frame times on the board are in frame times; with the
  32-row strips the board builds use, the lists take about 130 ms and one drag
  step 98 ms.
