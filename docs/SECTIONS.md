# ALERTS and STATUS

Two of Lookout's sections share one base class, so each file is only its
pages. The shell that hosts them, with the WIFI and BLE pages and SETTINGS,
is `src/lookout_app.h`.

| Section | File | Pages in Lookout |
| --- | --- | --- |
| ALERTS | `alerts_app.h` | ALERTS list (name, why, signal) and one alert with HUNT and ACK; HUNT meter |
| STATUS | `status_app.h` | STATUS cards; CHECKS |

## The shared base: `section_app.h`

`SectionApp` owns the widgets (list, detail, settings rows, cards, dialog,
keyboard, progress, bar chart, line graph, meter, facts), the frame around
them, drag scrolling, the keyboard's text buffer and the back arrow that asks a
host to close the section. A section says which page is showing and what kind
it is, fills that kind's model with one-line helpers (`row`, `field`,
`setting`, `card`, `ask`, `tabs`, `primary` and so on), and acts on taps.
`check()` reports whether every model is well formed; the tests call it on
every page they visit.

## Made-up data left in the source

Removed on November 12, 2026: the WARDRIVE, ZIGBEE, SESSIONS, DEVICE, FILES
and NODES sections, the ACTIVE side of WIFI and BLE, and the shell that
showed them. They showed only made-up data and Lookout never listed them.

Still in the source, and never shown by the shell (design intent, checked at
the desk by `tests/detector_test.cpp` and `tests/strip_test.cpp`):

- `alerts_app.h` and `status_app.h` fall back to the made-up tables in
  `handheld_data.h` (alerts, a WATCH tab, a LOGS tab) when built on their own
  without live data. `tests/sections_test.cpp` drives them that way.
- `recon_app.h` falls back to made-up networks, devices and probes when it is
  given no table, still has CLIENTS and CAPTURE pages the shell does not
  offer, and still takes a radio and a recorder (`hal_wifi.h`, `hal_ble.h`,
  `mock_jobs.h`) that the shell hands it as do-nothing stand-ins.

## Evidence and limits

- Desk: `tests/sections_test.cpp` drives both sections through the run loop in
  both orientations with no label cut off and every model well formed.
- Board: unknown for the shell in `lookout_app.h`; it has been compiled for
  the board and not yet flashed.
