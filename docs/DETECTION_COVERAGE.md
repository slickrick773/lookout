# Detection coverage and evidence

## Changed 2026-12-18

Some lines said more than their sign proves. Changed that day, and desk-checked only (`tests/watchlist_test.py`, `tests/detector_test.cpp`):

| Line | Was | Is |
|---|---|---|
| A Bluetooth name that only begins `Penguin` | FLOCK BATTERY, HIGH | FLOCK BATTERY, MED. `FS Ext Battery`, the pack's own name, stays HIGH |
| Company 09C8 (Xuntong) alone | FLOCK BATTERY, HIGH | FLOCK BATTERY, MED: the number says who made the radio module |
| A ten-digit name shaped like a dated serial | FLOCK BATTERY, MED | FLOCK BATTERY, marks the row |
| Axon's services FC81, FE6B, FE6C, company 034D, the name `Axon Device` | BODY CAM, HIGH | AXON GEAR, HIGH: the numbers say whose it is, not that it is a camera |
| Company 1A2B (registered to no one) | ACTION CAM, HIGH | ACTION CAM, marks the row |
| A name beginning `Launch` | ADULT TOY, HIGH | Off the list: an ordinary word |
| Gunshot sensor services 3100 to 3500 | GUNSHOT SENSOR, MED (for one day) | GUNSHOT SENSOR, marks the row |
| Company 08AA (DJI) | DRONE, MED | DJI GEAR, MED: the number is on its cameras and controllers too |

The list is 315 entries since: 210 prefixes, 84 Bluetooth lines, 21 names. Rows below that say otherwise for
these lines describe the list before this date.

## Read from the air, 2026-12-21

Three signals Lookout tells from the frame itself, not the list above (`src/air_alerts.h`): a Pwnagotchi's beacon, known by its fixed sender (PWNAGOTCHI, MED); a run of disconnect frames aimed at one network (DEAUTH FLOOD, HIGH); and an open network wearing a locked one's name, when no other open network in the same pass wears it too (EVIL TWIN, MED): a name open from two or more addresses is a provider's hotspots or a chain's guest network, and is not told. A copy is held thirty seconds before it is told, and dropped untold if a second open network with its name is heard in that time; such a name is then left alone for ten minutes. None proves an attack on its own — the Pwnagotchi sender can be copied (this project's own test pad copies it), and a same-name open network is also what a guest network makes — so only the sustained per-network deauth run is a high. The flood counts one network's run, not a sum across unrelated networks, and the address shown is that network, not the sender.

## Coverage added 2026-12-13: Google Find Hub trackers

| Evidence | Presentation and policy | Source | Board evidence |
| --- | --- | --- | --- |
| Data for service FEAA beginning 40 or 41, from a device that sends no maker number | FIND HUB TAG; marks the row, an alert once its address has been listed ten minutes and is still heard; TRACKERS switch | Google's Find Hub Network accessory specification, read 2026-12-13: frame type 40, and 41 in the mode against unwanted tracking | Desk only; none heard |

What the address-tied ten minutes means for it. In its ordinary mode the tracker changes its
address about every 1024 seconds (the specification's figure), and each address is a new row
with its own clock. One that stays near is told ten minutes on if its address had that long
left, otherwise ten minutes into its next address: ten to twenty minutes after it was first
heard, and again ten minutes into each address after that. In the mode against unwanted
tracking (41) the address changes once a day and the ten minutes are as any tracker's.
Eddystone beacons send data for the same service beginning 00, 10, 20 or 30 and match nothing.

Limits: a build 12 node does not send what a service's data begins with, so only the
handheld's own radio can tell one until nodes are built from Skateboard 06ef5ba or later; a
device that sends a maker number, or data for another service first in a pass, is not tried;
the specification does not say whether a tracker's other advertisements share its address.

## Coverage added 2026-12-08: more makers, and room for them

The list's number is two bytes since Skateboard b424cf5, so the three parts together may pass
255: 210 prefixes, 84 Bluetooth lines and 21 names are 315 entries since 2026-12-17. Each prefix below was read
in the IEEE registry files (oui.csv, mam.csv, iab.csv) as fetched 2026-12-07; Osmo's second on 2026-12-15, when all 206
before it were found there still, under the makers the list gives them.

| Maker | Prefixes added | Presentation and policy | Board evidence |
| --- | --- | --- | --- |
| L-3 Mobile-Vision | 2 (36-bit) | BODY CAM, HIGH, as its first block | Desk only |
| DJI | 5: one of SZ DJI's, four of DJI Baiwang's | DRONE, marks the row | Desk only |
| DJI Osmo | 2 (the second 2026-12-15) | ACTION CAM, HIGH. Its gimbals and microphones are registered there too | Desk only |
| Nexar | 1 | DASH CAM, HIGH | Desk only |
| Autel Robotics | 1 (28-bit) | DRONE, marks the row | Desk only |
| Parrot | 5 | DRONE, marks the row. Its car kits are in the two oldest blocks | Desk only |
| Peplink, Pepwave | 6 | VEHICLE, marks the row since 2026-12-13 (HIGH 2026-12-09 to 12-13), by the owner's ruling | Told on a ride: 6 addresses, a handheld's Drives 043 to 045 (2026-12-12) |
| Inseego | 5 | VEHICLE, marks the row since 2026-12-13 (HIGH 2026-12-09 to 12-13), by the owner's ruling | Told on a ride: 16 addresses, the same three drives |

Taken out: Genetec's A4:14:F2, which no registry file holds. It is dropped by a `drop` row in
the supplement; the vetted file is as it was. Peplink and Inseego are the class of
Cradlepoint; they alerted as it did from 2026-12-09, and all four routers (Cradlepoint,
AirLink, Inseego, Peplink) mark the row only since 2026-12-13, by the owner's ruling,
after 62 of the 91 addresses told on a handheld's Drives 043 to 045 were theirs. Inseego also makes
the pocket hotspots carriers sell. While they only marked the row, one ride (a
handheld's Drive 034, 12.4 minutes) met 5 addresses of each, beside 33 told.

Seen and left alone: the vetted file's 00:0A:B1 is registered to GENETEC Corporation of Tokyo,
which may not be the Genetec of plate readers; Gamber-Johnson, Swann and Havis have blocks
under other spellings; Geotab, CalAmp, Zonar and Omnitracs are not on the list.

Switches (ALERTS in settings) since the same day: ADULT TOYS, and RADIOS + TOOLS (police radio,
radar and lightbar makers, gunshot sensors, Flipper, Pineapple, Meshtastic, wardriving rigs).
Both start on. An alert's row says which radio heard it and what the thing is.

## Coverage added 2026-12-07: adult toys

Owner's ruling of the day: they alert. Bluetooth only, label ADULT TOY. In no family then;
since 2026-12-08 the ADULT TOYS switch turns them off.

| Evidence | Presentation and policy | Source | Board evidence |
| --- | --- | --- | --- |
| Names beginning `LVS-` or `LOVE-` (Lovense) | ADULT TOY, HIGH | The open buttplug.io device files, version 5.57, read 2026-12-07: the names its toys give themselves, self-reported | Desk only |
| Maker number 026C with FF 21 after it (Lovense) | ADULT TOY, HIGH | Same. The number is registered to someone else: used unregistered, so the two bytes are part of the match | Desk only |
| A name beginning `SF ` from a radio with maker number 005D, both at once (Satisfyer) | ADULT TOY, HIGH | Same. 005D is Realtek's, in a great many things: neither half alone matches | Desk only |
| Maker numbers 05A5 (Kiiroo BV), 0285 (WOWTech Canada: We-Vibe, Womanizer), 0B51 (FUN FACTORY GmbH) | ADULT TOY, HIGH | [Bluetooth SIG Assigned Numbers](https://www.bluetooth.com/specifications/assigned-numbers/), read 2026-12-07. Whether their toys send the number is unknown | Desk only |
| Names beginning `OhMiBod`, `The Handy`, `OHD_hw`, `HISMITH` | ADULT TOY, HIGH | The buttplug.io device files, as above | Desk only |
| Names beginning `KEON`, `Onyx2`, `Launch` (Kiiroo), since 2026-12-10 by the owner's ruling | ADULT TOY, HIGH | The buttplug.io device files, version 5.57, read again 2026-12-10. So `KEON WIFI`, `KEON2` and `Onyx2.1` match; `Keon R2`, `Keon Wifi`, `Onyx+` and `ONYX` do not. `Launch` is an ordinary word: anything named from it is told | Desk only |

Not covered, and why: We-Vibe, Lelo, Svakom, Magic Motion and most of Kiiroo's name their toys
in ordinary words (Sync, Nova, Switch, Curve; Launch too, which is on the list all the same
since 2026-12-10), which would cry wolf; their own services
are 128-bit and the list matches 16-bit ones. A Bluetooth name is compared with capitals as
sent. No maker of these has a 16-bit service registered. 249 of 255 entries are now used.

## Coverage added 2026-12-05: cameras

Owner's ruling of the day: dash, body and action cameras alert; fixed home, doorbell and CCTV
cameras mark the row and are logged (corroborating).

| Evidence | Presentation and policy | Source | Board evidence |
| --- | --- | --- | --- |
| Dash camera makers' prefixes: BlackVue (Pittasoft) 1, Thinkware 1, Netradyne 1 (28 bits), 70mai 2, DDPAI 1 (28 bits), Motive 1 (28 bits) | Maker's label, HIGH, cameras family | IEEE registry, read from the local IEEE-derived snapshot of 2026-11-02 | Desk only |
| Action camera makers' prefixes: GoPro 8, Insta360 (Arashi Vision) 1 | Maker's label, HIGH, cameras family | Same | Desk only |
| Fixed camera makers' prefixes, 69 in all: Ring 13, Blink 6, Wyze 6, Uniview 5, Amcrest 4, Axis 4, Arlo 3, Hanwha 3, SkyBell 3, Tiandy 3, March Networks 2, Swann 2, and one each for Lorex, Reolink, Zmodo, Vivotek, Mobotix, GeoVision, ACTi, IDIS, Digital Watchdog, Speco, i-PRO, LILIN, Rhombus, Eagle Eye and Hikvision | Maker's label, corroborating, cameras family | Same | Desk only |
| Network names beginning BlackVue, VIOFO, 70mai, Nextbase, Thinkware, DDPAI, Vantrue, Rexing, ROVE_, CarDV, DashCam | DASH CAM, HIGH on first sighting | Makers' default names as commonly reported; self-reported, not a registry | Desk only |
| Network names beginning GoPro | ACTION CAM, HIGH on first sighting | Same | Desk only |
| GoPro maker number 02F2, services FEA6 and FEA5 | ACTION CAM, HIGH | [Bluetooth SIG Assigned Numbers](https://www.bluetooth.com/specifications/assigned-numbers/), checked 2026-12-05 | Desk only |
| Insta360 maker number 10D7 (Arashi Vision) | ACTION CAM, HIGH | Same | Desk only |
| Maker number 1A2B | ACTION CAM, HIGH | Field report: not registered to anyone; one camera sent it on a drive, 2026-12-05, heard by another tool, from an address in Arashi Vision's registered block | Desk only; something else may send it |

What decided the fixed-camera makers: addresses on a card, fourteen drives and their
client logs, counted against each maker's blocks (counts only). Ring 119, Wyze 83, Arlo 24,
Blink 16, Lorex 6, Amcrest 3, SkyBell 2, Hikvision 2 (both in the one block listed); BlackVue 4
and 70mai 3 among the dash cameras; none for Dahua, EZVIZ, GoPro, Insta360 or the CCTV makers
that are wired more often than not. Nearly all were Wi-Fi clients, which only the handheld
hears, and only on the channel it is on.

Not covered, and why: Hikvision's other 85 blocks, Dahua's 33 and EZVIZ's 15 do not fit (181
of 199 prefixes are used; 238 of 255 entries in all then; 249 since the adult toys). TP-Link, Amazon, Google, Anker, Ubiquiti,
Garmin and Nest make too much else for their address to mean a camera. Lytx stays
corroborating by the ruling of 2026-11-17. A dash camera on a general Wi-Fi chip with a
renamed network is not caught. Bluetooth entries wait on the handheld hearing more Bluetooth.

The rule number a match carries moved for every Bluetooth and name entry (85 more prefixes go
before them) and for some prefixes; a bench tool that keeps expected rule numbers for an
earlier build needs them again.

## Synthetic receiver checks, 2026-11-20

Skinwalker `5096a1a` records these observations against Lookout `b7c2f5f`.

| Fixture | Owner-observed positive | One-character control |
| --- | --- | --- |
| Axon AB2 and AB4 AP names | Both showed BODY CAM and HIGH. | Both X-spelled controls appeared in Nearby without a displayed HIGH. |
| Axon AB3 AP name | The owner saw NEW and HIGH. The rule label was not read back. | Reception of the X-spelled control remains unknown. |
| Flock BLE name | The revised handheld showed HIGH. First-sighting timing passed at the desk. | The Mac decoded the control. Lookout reception and the on-board negative outcome remain unknown. |

**Axon model directed probes.** Skinwalker `18ba85d` records BODY CAM / WIFI CLIENT / HIGH on Lookout for each requested SSID: `AB2-SYNTH`, `AB3-SYNTH` and `AB4-SYNTH`. During the three control runs, the marked-client count held at three across 44 sampled receiver scans. The owner saw all three X-spelled names, but the screen was unspecified and earlier AP fixtures used the same names. Individual control reception in Probes remains unconfirmed.

All six fixture runs returned to idle with zero driver rejections. D was restored and the write verified.

## Synthetic receiver checks, 2026-11-19

Skinwalker `43c2b3e` contains the directed-probe fixtures tested against Lookout `763ea77`.

| Path | Measured | Still open |
| --- | --- | --- |
| Axon AP name | The owner saw BODY CAM HIGH with last heard zero seconds and confirmed reception of the one-character near-miss. | Near-miss HIGH state was not explicitly reported. |
| Flock AP name | The owner saw FLOCK NAME HIGH for `Flock-SYNTH`, last heard zero seconds. The owner saw `FlocX-SYNTH` in Nearby without HIGH, its name hidden. Both Flock AP fixtures stopped. D was restored to its prior firmware and the write verified. | Cause of the displayed wording is unknown. This AP run did not test BLE, vendor prefixes or directed probes. |
| Flock directed probe | The owner confirmed FLOCK NAME / WIFI CLIENT / HIGH for the positive. In Probes, the second client showed the X-spelled requested SSID, a random address and no displayed HIGH. | Both runs expired idle. Each reported 30 driver-accepted scans and zero rejections. Individual over-the-air scan counts were not measured. D was restored and the write verified. |
| Pineapple AP name | The channel-6 positive fixture appeared at HIGH after a scanner node began reporting. The owner saw the near-miss AP in Nearby with unknown vendor and no visible HIGH. | AP-name acceptance complete. |
| Pineapple directed probe | During the channel-1 positive run the owner saw PINEAPPLE HIGH, LAST HEARD 0 seconds and KIND WIFI CLIENT on the same alert. A new marked sender coincided with the run. The evidence identifies a client requesting the prefixed SSID. | Owner confirmed the second client requested `PineapplX_SYNTH` in Probes. The aggregate marked-prober count stayed at one across all 24 sampled control scans. No separate per-client alert-history check was recorded. |
| Axon BLE | The owner confirmed HIGH for services FC81, FE6B and FE6C and company 034D. FC81 also had a BODY CAM detail readback. Each signature raised HIGH on its first desk sighting. | Lookout received the adjacent FC80 service control. Its alert history is unknown. |
| Find My persistence | The owner saw the same fresh fixture row progress from LOW CONFIDENCE to HIGH. The aggregate HIGH counter rose about 602 seconds after the first match. | The displayed promotion reason was not recorded. |

## Coverage added 2026-11-17

| Evidence | Presentation and policy | Source | Board evidence |
| --- | --- | --- | --- |
| Samsara C0:D3:91:E0/28 | HIGH by owner ruling, cameras family | [IEEE MA-M registry](https://standards-oui.ieee.org/oui28/mam.csv), checked 2026-11-17 | Not checked; missed drive camera address unknown |
| Lytx 50:DF:95/24 | Existing corroborating Lytx tier, cameras family | [IEEE MA-L registry](https://standards-oui.ieee.org/oui/oui.csv), checked 2026-11-17 | Desk only |
| Chipolo services FE33/FE65 and company 08C3 | TRACKER; existing tracker staying policy | [Bluetooth SIG Assigned Numbers](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Assigned_Numbers/out/en/index-en.html); compared with SquachWatch signature data | Desk only |
| Flipper services 3081/3082/3083 | FLIPPER, HIGH by owner ruling | [SquachWatch signature data](https://github.com/skizzophrenic/SquachWatch-CYD), inspected local checkout | New service path desk only |
| BodyWorn/Flock advertised-name prefixes | BODY CAM MED since 2026-12-18 (marked only before); FLOCK NAME HIGH on first sighting | Same SquachWatch source; names are self-reported evidence | Owner observed Flock BLE LOW before the tier change and HIGH on the revised handheld. First-sighting timing passed at the desk. BLE near-miss board check pending. |
| Names beginning `Penguin` or `FS Ext Batte`, company 09C8 (Xuntong), since 2026-12-17 | FLOCK BATTERY, cameras family: HIGH by any of the three (the company alone by the owner's ruling) | [flock-you's notes from a Flock camera's firmware](https://github.com/colonelpanichacks/flock-you/blob/main/datasets/firmware_derived_signatures.md) (MIT; facts only): the battery pack's name is `Penguin-` and ten digits, or `FS Ext Battery`. On 2026-12-15 a phone app fed by Lookout named two such devices Flock cameras, and Lookout had no rule for them | Desk only. What else sends 09C8 is unknown. [One published packet](https://www.ryanohoro.com/post/spotting-flock-safety-s-falcon-cameras) has 09C8 in the scan response, which PASSIVE SCAN does not ask for; the name is probably in the advertisement. Firmware since March 2025 is said to send ten digits for a name, so with PASSIVE SCAN on newer packs may be missed |
| A name of ten digits that begin with a year's last digit, a month and a day, since 2026-12-17 | FLOCK BATTERY, MED: newer packs are said to send the serial number with no `Penguin`, and PASSIVE SCAN hears no scan response | [ryanohoro.com](https://www.ryanohoro.com/post/spotting-flock-safety-s-falcon-cameras) for the change of name; the shape was counted by us in flock-you's public rows, 17,398 of 17,399 serials from 2022 and 2023. About 3 in 100 made-up ten-digit names would fit | Desk only. That later packs keep the shape is inference |
| Asking for any Wi-Fi network from an address block of the module Flock's cameras are said to use (Liteon, 22 blocks), since 2026-12-17 | FLOCK WI-FI: MED when the request's fields are also in the order theirs are, otherwise the row is only marked, as laptops carry Liteon too (`src/flock_probe.h`) | flock-you's published notes (MIT; facts only), with nitekry, DeFlockJoplin and nsm_barii named there; the blocks checked in the local IEEE registry snapshot | Desk only. A node must be built after this date to pass it on |
| Flipper 0x0E29, service 3080; DJI 0x08AA; Motorola Solutions 0x04EC, FD8E, FE04; Verkada FD3A, FD3B, FC2C; Axis 0x0D5B; PLAUD 0x0FB2; Insta360 FC2D to FC30; since 2026-12-17 | FLIPPER and ACTION CAM HIGH; DRONE, RADIO and RECORDER MED since 2026-12-18 (the owner's word); CAMERA only marks the row | Bluetooth SIG's lists, checked 2026-12-17: each number is registered to that maker. That the thing sends it is not shown | Desk only |
| Flipper 0C:FA:22, Teal Drones B0:30:C8, Firetide 00:18:C2, since 2026-12-17 | FLIPPER HIGH; DRONE and CAMERA mark the row | The local IEEE registry snapshot, looked up 2026-12-17 | Desk only |
| Registered manufacturer IDs | APPLE, SAMSUNG, MICROSOFT, GOOGLE, GARMIN, BOSE, SONY, SONOS, CHIPOLO when no advertised name | Bluetooth SIG company identifiers, checked 2026-11-17 | Apple labels owner-observed on board; remaining labels desk only; no device-type claim |

The manufacturer labels do not create detections, change names in the tracker,
or infer a camera/phone model. FIND searches what the row displays; NAMED ONLY
still requires an advertised name. Samsara maker-prefix matches are HIGH by
owner choice; this is severity policy, not proof of a camera model. The supplemental CSV is the source for the new Samsara
prefix; generated watchlist output is reproducible through the existing tool.

## Owner severity ruling, 2026-11-17

Samsara's three OUI allocations and all four Flipper name/service entries
are HIGH. Cradlepoint remains HIGH (until 2026-12-13: mark only, as above). Wi-Fi Pineapple already matches HIGH by
the documented `Pineapple_` setup SSID prefix. Names can be changed or copied;
this signature does not detect every Pineapple or prove hostile activity.

Trackers remain LOW initially. The existing implementation promotes them after
ten minutes listed and heard again; it does not establish travel together.
The owner explicitly retained that ten-minute rule, including stationary presence.
AirLink marks the row and does not alert alone, as the other three routers, since the owner's ruling of
2026-12-13 above; the earlier ruling that kept it HIGH is superseded. Since 2026-12-17 a promoted tracker's page
also says in how many places it was heard (HEARD IN), which is the only sign of travel it gives.
These severity edits are desk-tested only until a new build is checked on board.

## Correctness changes

- Higher-tier evidence can upgrade an earlier weaker match. Equal-tier
  precedence and most-specific OUI matching stay intact. Promotion emits one
  notification, including after a long gap; existing high alerts do not downgrade.
- GAP RSSI 127 means unavailable. Such a packet can still supply a name or
  detection evidence, but cannot produce maximum strength or renew Hunt's
  valid-signal age. Unknown signal displays as `--` or `NO SIGNAL`.
- Standard Bluetooth-base UUIDs encoded in 128-bit form normalize to their
  actual 16-bit service. Arbitrary vendor UUIDs must not be truncated into matches.
- Up to eight distinct service identifiers per pass are retained. This remains
  a bound, not a claim that every advertised service is retained.

## What the reference projects do differently

SquachWatch uses continuous scanning and duplicate reports, supplies labels
for otherwise unnamed devices, and changes Wi-Fi workload during raw BLE
scanning. [ChimeraBLE](https://github.com/MatthewKuKanich/ChimeraBLE/blob/main/src/scanner.cpp)
uses a dedicated target-focused Hunt configuration. Those radio changes were
not copied: Lookout must continue unattended detection while Hunt is open.

## Limits that remain

The C5 radio and iPhone scanner do not provide interchangeable identities or
names. Lookout follows a selected BLE address and does not silently merge a
new address into the same physical device. The controlled laptop advertiser
was received by name and successfully hunted; its later loss coincided with
the transmitter's programmed stop. That does not prove general discovery
parity, continuous reception of every device, or the missed Samsara camera.

Bare FEAA is not treated as a tracker: ordinary Eddystone uses it too. Generic
Meta services are not labeled as proof of glasses. Bluetooth Classic skimmer
names are not represented as C5 BLE coverage. No changes to stale thresholds,
Home policy, bridge, node protocol, or recording file format are part of this step.
