# Direction finding bench test

The RADAR page was removed on 2026-12-01: its angles carried no bearing, and FIND took its
place for finding one thing. SWEEP (a bearing from one turn with the gyro) is parked on the local
branch `park/sweep`; a radar that shows which way things are waits on a directional antenna.
What follows is the earlier plan, kept for that work.

The old RADAR drew signal strength and gave each contact a stable
display angle. Replace the angle with a direction estimate only after testing
whether the handheld can recover a useful direction from measured movement
and repeated signal readings.

## First run

Use one stationary Wi-Fi AP on one fixed channel. A room with space for two
crossing paths is sufficient for a first repeatability check. Record indoor
and outdoor trials separately because reflections can change the gradient. Mark two
intersecting walking lines and survey the AP position relative to their
intersection. At each marked stop, hold the handheld at the same orientation
and collect several fresh readings. Walk each line in both directions.
Repeat with the AP moved to a different quadrant. Use the same handheld
receiver for all samples. Record reception time, sample position, channel
and RSSI for the selected test target. Keep raw captures outside the repos.

Fit the change in median RSSI along the two axes and compare the direction of
increasing signal with the surveyed bearing at the intersection. Report
angular error, agreement between repeat walks and how often the estimate
could be produced. Include a straight-line run and a flat or inconsistent
signal run to check that ambiguous data produces no two-dimensional estimate.

## What goes on the screen

Use a fixed reference such as north for the first outdoor screen. Show an
estimated direction only when both axes have usable samples and repeat
measurements agree. Keep RSSI as signal strength. Distance in metres and a
heading-relative arrow require separate measurements. Use the bench results
to set acceptance thresholds before wiring an estimate into Lookout.

Skateboard owns the reusable estimator and rendering. Lookout selects the
target and supplies timestamped receiver observations and positions.

## Desk tool

For each AP placement, prepare one CSV with columns
`run,east_m,north_m,rssi_dbm`. Give the outbound and return pairs separate
run labels, with both axes represented in each run. Enter offsets in metres
from the surveyed intersection. Keep raw timestamps with the original
capture and use the same coordinate for all samples taken at a stop.

Run `python3 tools/radar_bench.py readings.csv --bearing 45`, replacing
45 with the surveyed bearing clockwise from north. The tool fits a plane
to the stop medians and uses its slope in east and north to find the
compass direction of increasing signal. Each run reports its angle, error,
and slope in dB per metre. Flat and nearly collinear inputs produce no
estimate. Noisy runs may still return an angle, so compare repeat runs
before deciding what the firmware should show. The summary reports usable runs
out of all runs, median and worst angular error, and the largest pairwise
disagreement between usable runs. One usable run cannot measure repeatability.
Keep one source position per input file.

Navigation idea for a later UI review: consider HOME, ALERTS, NEARBY and
RADAR on the bottom bar, with REC moved near recording status. Check both
orientations and keep recording within easy reach before changing the bar.

## Guided handheld prototype (design)

Select one live Wi-Fi contact and tap GUIDED RADAR. Use the handheld receiver
alone. Keep the source stationary and keep the handheld at one height and
physical orientation. Choose a center and a forward mark in the room. Forward
is relative to that mark, independent of portrait or landscape display mode.

Visit LEFT, RIGHT, FRONT and BACK, each the same distance from center (about
20 inches in the first bench). At each mark tap CAPTURE. Show the stop name
and sample count out of three. Accept one new observation at a time from the
selected target on its original channel. Ignore cached rows and redraws.
Equal dBm readings count when the underlying sightings are distinct.
Allow a stop to be retaken. If the source changes, nodes contribute readings,
or the fixture restarts, start a new pass. Cancel discards the partial pass.

Use the median at each stop. For equal offsets, the right-minus-left and
front-minus-back differences give the two components of increasing RSSI.
Render a coarse room-relative result only after a repeat supports it.
Show NO CLEAR DIRECTION for a flat or inconsistent result. A single pass
may show its measured stop medians while waiting for the repeat. Confidence
thresholds remain a bench decision. Keep the displayed result tied to the
completed measurement and offer a new measurement when the operator moves.

Desk acceptance covers ties, flat signals, contradictory passes, missing
targets, repeated frames, channel changes, retakes, cancellation and both
orientations. Hardware acceptance repeats the ahead and right placements
from the manual bench and adds left and rear placements with the same board
orientations. Compare against the floor marks and record both angular error
and how often the firmware withholds a result.

## Repeat-cue review candidate

The prototype now offers REPEAT after the first four medians. The second pass
starts at BACK and takes the stops in reverse order. Each stop takes three
fresh readings after CAPTURE. Lookout compares the two opposing median pairs
for each axis. A pass nominates its strongest axis only with at least 6 dB
contrast and a lead of at least 3 dB over the other axis. Matching nominations
show LIKELY LEFT, RIGHT, FRONT or BACK relative to the marks. All other pairs
show NO CLEAR DIRECTION. These thresholds are design choices. The two
placements used to develop them cannot establish accuracy on unseen data.

For review, inspect target continuity, fresh-sample counting, equal-offset
geometry, and the decision to withhold a direction. A stationary source and
consistent handheld orientation are operator assumptions. The firmware cannot
detect movement of the source or a brief transmitter restart between scans.
A dominant diagonal can change sector between repeats. Absolute heading,
range, and stationary single-receiver direction remain unknown.

Hardware acceptance for the cue is pending. Use blind placements in all four
directions, diagonal positions and a second room. Record wrong directions
and withheld results alongside correct cues. Keep RF captures outside Git.
