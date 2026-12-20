# Channels, Waterfall and C5 spectrum bench

Use the full content area in landscape and portrait. Keep one compact control
row with a band selector and preserve full-size channel labels. Channels shows
recent Wi-Fi network counts on a stable scale. Waterfall shows the same
measurement over elapsed time, newest at the top, with a count legend and
matching channel positions. Share the selected channel between views. Give
missing data a distinct appearance where scan coverage is known.

Visual references: CYD Wi-Fi Analyzer for touchscreen controls, Leviathan and
WiFiBox for compact waterfalls, RF Suite for channel inspection, and Gqrx for
aligning live data with history. Shared rendering belongs in Skateboard;
Lookout supplies the observations and chooses which views to expose.

## Raw I/Q bench

[ESPARGOS ESP-SDR](https://github.com/ESPARGOS/esp-sdr) documents raw I/Q
snapshots on the ESP32-C5 in the 2.4 and 5 GHz bands. The upstream viewer
documents gaps between snapshots and uncalibrated gain. Coexistence with
Lookout has yet to be measured.

1. On a spare C5, verify repeatable peaks from one controlled Wi-Fi source
   in each band. Record span, snapshot duration, update cadence and gaps.
   Display relative power until calibration supports an absolute scale.
2. If standalone capture works, compare detection-only against a bounded I/Q
   capture schedule using identical controlled targets. Compare Wi-Fi and BLE
   first-alert delay, missed appearances, longest reception gap, queue losses
   and touch response. Check node reports and recording while capture is active.
3. Choose whether to run capture on the handheld or a dedicated node using
   those measurements. Prototype the spectrum trace and waterfall after the
   capture path demonstrates usable coverage and acceptable detection delay.

Keep the Wi-Fi network-count waterfall and I/Q power waterfall labeled with
their own measurements. Keep raw bench captures out of the repositories.

## Home and menu review

Try a one-tap PROBES shortcut from Home when the live probe listener is
available. Keep the recent HIGH panels, overflow and scan-health warnings
prominent. Check both orientations before choosing the shortcut placement.

Order the menu with feature tiles first, followed by FILES, STATUS and
SETTINGS. SETTINGS is the final tile. Preserve access to live PROBES from
the feature tiles.
