# BLE fixture receiver for Last Run

Build environment `lookout_fixture_ble_bench`. Host check: `make fixture-ble-test`.
The standard handheld environments omit the serial receiver. Use 115200 baud,
ASCII decimal numbers, comma separators and newline termination. Ignore unrelated
log prefixes. One host owns the serial stream. Commands are consumed at the end
of each BLE pass, after that pass has been scored.

1. With the transmitter idle and previous advertisements drained, send
   `ARM,<id>` using a fresh, increasing positive 32-bit run ID. Wait for
   `BF1,ARM,<id>,<base>` before starting transmission. The base pass is excluded.
2. Record each `BF1,P,<id>,<pass>,<quality>,<heardMask>,<rule1>,<evidence1>,<rule18>,<evidence18>,<rule21>,<evidence21>,<rule22>,<evidence22>`.
   Mask bits 0 through 3 correspond to synthetic fixture IDs 1 (3082),
   18 (name), 21 (3081), and 22 (3083). A set bit means the scan pass retained
   that identity. Each fixture is counted at most once per pass.
3. Stop the transmitter before sending `END,<id>`. The receiver includes the
   pass in progress and freezes at that boundary. Keep the transmitter silent
   through `BF1,END,<id>,<base>,<last>,<faultOr>`. A repeated END returns the
   frozen result until another run starts. Repeating ARM for the active ID
   returns the original base; it never clears observations.

Rule is the combined watchlist index (one-based); zero means a current row
was unmatched. Evidence is tracker-derived LOW=0, MED=1, HIGH=2. Classification
uses the published row updated in this pass, including any advertisement fields
retained by the tracker. A fresh sighting can refresh an already matched row.
Use a fresh receiver table for first-sighting tests. A -1 field is unavailable.
The interface measures neither an emitted alert event nor display on screen.

Quality bits: 1 quarantined, 2 publication failed, 4 input overflow or reports
turned away, 8 heard fixture missing a current classified row, 16 discontinuous
pass sequence. A quarantined pass yields no usable sighting data. A publication
failure can retain positive sighting evidence without classification.

A complete capture requires matching ARM and END, last greater than base,
every pass from base+1 through last exactly once in order, valid full records,
and zero quality bits throughout. Check that END's faultOr equals the OR of all
pass flags. A gap, malformed record, reset, serial disconnect, stopped scanner
or missing boundary makes the run incomplete. Use a host deadline for missing
replies. Keep positive observations from intact records; leave unobserved
stages unknown on incomplete runs. Even a complete zero mask measures only
what the receiver retained during those passes.

## Guided Test receipts

The camping receipt environment `lookout_camp_receipts` adds Tracker slots
24, 25, 26 and 27 to the four original Flipper slots. The extra mask bits
and four additional rule/evidence pairs use that order. Ordinary camping
firmware omits this bench protocol.

Connect both handhelds to the Mac and run Skinwalker's BLE Last Run relay
before selecting the test. Wait for the receiver to arm. A fresh run token
binds the receipt to the transmitter and a matching acknowledgment confirms
it reached Skinwalker. Stop after at least two complete BLE scan boundaries.
Incomplete or missing receiver data stays unknown. A complete capture with
interior passes can report zero sightings explicitly.
