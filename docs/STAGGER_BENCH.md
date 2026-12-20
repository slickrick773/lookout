# Three-scanner staggered visits

The ordinary schedule partitions 37 channels across three blocking scanners.
The bench schedule shares channels 6 and 9 across all three while keeping each
remaining channel on its original scanner. Place the channel-6 visit at
zero, one third, or two thirds of each node's list according to its fleet
position. Place channel 9 half a list farther on, wrapping at the end.
These are offsets in independently running lists. Their clocks can drift.

## Reproduce

1. Build the handheld environment `lookout_stagger_bench`. Enable NODES,
   turn Phone Bridge off, and power three reporting scanners. Use
   `node_visit_bench` for A and D and `node_productive_bench` for C.
   The runner switches C to ordinary blocking sweeps.
2. Use the overlapping-6-9-v1 fixtures on E and F. E supplies the
   channel-6 background load and must support both the ordinary AP and
   late-channel AP selector commands. Each actor offers 20 separately
   numbered two-second targets over 120 seconds. Keep board positions fixed.
3. With the handheld on battery, connect A, C, D, E and F to USB data.
   Use Python 3.10+ with pyserial. Run
   `python3 tools/stagger_bench.py --A PORT_A --C PORT_C --D PORT_D --E PORT_E --F PORT_F --output RESULTS.jsonl`,
   substituting the identified ports and a new output file outside the checkout.
4. The runner selects each plan through a fixture report, checks which
   nodes actually visited the two channels, and repeats in ordinary,
   staggered, staggered, ordinary order. It requires all 20 ordinals accepted
   per transmitter and a continuous sequence of visit records per scanner.
   Restore the published handheld firmware after the bench.

## Measured

| Run | Channel 6 caught / 20 | Channel 9 caught / 20 | Longest gap on 6 (s) | On 9 (s) | On other channels (s) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Ordinary first | 8 | 11 | 2.748 | 2.631 | 2.888 |
| Staggered second | 15 | 20 | 2.435 | 2.376 | 3.360 |
| Staggered first | 15 | 18 | 2.548 | 2.548 | 3.392 |
| Ordinary second | 11 | 11 | 2.647 | 2.724 | 2.884 |

A catch is a target ordinal returned by at least one scanner. Merge the
three masks with bitwise OR before counting. Gaps are start-to-start times
between successful visits across the fleet. The runner estimates the clock
offset for each scanner from adjacent visit records on a common host clock,
and includes gaps that straddle the transmission-window boundaries. All 37
assigned channels were observed. The experiment measured scanner catches;
handheld delivery, alert latency, automatic channel choice and field
performance remain open for this policy.

## Automatic channel selection

Build the handheld environment `lookout_auto_stagger_bench`. Three live
scanners share up to two channels with recent direct Wi-Fi HIGH reports.
Each channel expires 15 seconds after its last qualifying report. Scanners
receive the revised plan on their next assignment. With fewer than three
scanners, ordinary channel division applies.

Power the handheld on battery with NODES enabled and Phone Bridge off.
Connect three instrumented scanners and both synthetic transmitters to the
host. The transmitters must support an idle command (0) and a continuous
direct-HIGH fixture (p), with E on channel 6 and F on channel 9. Check the
actual channel in each start acknowledgement. A channel-9 window transmitter
whose continuous fixture still uses channel 6 is unsuitable for this test.

Run `tools/fleet_selection_bench.py` with the same five port options as the
fixed-schedule runner. It checks the channels each scanner actually visits,
including its original channels, after each transition. The settle and
observation intervals establish bounds on convergence. They do not measure
the exact first changed assignment or brief-target catch rate.
