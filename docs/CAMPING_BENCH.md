# One scanner camping on a productive channel

The comparison uses the same three scanners in blocking mode. Both policies
start with a recent direct Wi-Fi HIGH on channel 6. Staggering adds channel 6
to each scanner’s ordinary assignment at different offsets. Camping dedicates
one scanner to channel 6 and divides the other 36 channels between the other
two. The camping scanner still returns to the reporting channel to send its
results. A productive channel expires 15 seconds after its last qualifying
report. Field use still needs a comparison against the production schedule.

## Reproduce

Use the `lookout_stagger_score_bench` and `lookout_camp_score_bench`
handheld environments. Keep the same three node positions, power sources,
blocking scanner firmware and transmitter for all four runs. Use the fleet
flasher’s board identity check. Start each trial with a fresh handheld boot
on Home, NODES on and Phone Bridge off. Run stagger, camp, camp, stagger.

The transmitter is the channel-6 brief-window fixture. The seed command
`p` starts an ordinary test AP whose name matches a direct HIGH. Command
`l` runs 40 background identities and 20 separately numbered two-second
targets, one in each six-second interval. In the Skinwalker windows6
fixture, use the 11-byte name `Pineapple_X` followed by the two ordinal
digits on **brief targets only**. Keep the background names and identities
unchanged. Emit `OFFER,first=<ordinal>,elapsed_ms=<elapsed>` once, when the
driver first accepts a brief target frame. The start acknowledgement alone
precedes this first transmission opportunity.

Run `tools/camping_bench.py` using Python 3.10+ with pyserial. Pass the three
scanner ports as `--A`, `--C`, `--D`, the transmitter as `--TX`, and the
handheld as `--H`. Supply `--mode stagger` or `--mode camp` and a new
`--output` file outside the checkout. The runner checks observed ownership
before each trial and drains reports after the transmitter stops.

## Measurement

- **Caught** counts unique target ordinals across the three scanner readbacks.
- **Delivered** counts ordinals decoded in node reports by the handheld.
- **Matched** counts distinct ordinal-specific HIGH markers received over USB.
  A missing marker leaves classification for that ordinal unconfirmed.
- **First visible alert** runs from the host-observed first accepted brief
  target frame to the completed display write showing the first classified
  brief target. The continuous seed is excluded. Serial transport adds
  uncertainty to both endpoints.
- **Revisit gap** is the longest start-to-start interval for a channel across
  the fleet. Scanner visit sequences must be continuous. The runner aligns
  device clocks to host timestamps and includes gaps crossing either edge
  of the transmitter window. The alert and revisit clocks measure different
  events.

## Hardware results

Each trial offered 20 synthetic two-second targets on channel 6. The transmitter accepted at least one frame in every window.

| Trial | Caught | Delivered | HIGH markers | First alert (s) | Worst gap on 6 (s) | Worst gap elsewhere (s) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Stagger 1 | 17 | 17 | 16 | 4.075 | 2.422 | 3.153 |
| Camp 1 | 20 | 20 | 20 | 1.544 | 0.476 | 3.853 |
| Camp 2 | 20 | 20 | 20 | 3.227 | 0.546 | 3.883 |
| Stagger 2 | 19 | 19 | 19 | 1.010 | 2.407 | 3.210 |

Every scanner catch reached the handheld. In Stagger 1 the host recorded
16 ordinal-specific HIGH markers for 17 deliveries. The first completed
target frame was captured. The missing ordinal-specific marker alone cannot
establish a classification failure. Camping delivered more targets in each
pair, at the cost of longer gaps on the other channels. First-alert latency
favored camping in the first pair and staggering in the reverse pair.

Maximum observed revisit gaps in seconds, by channel and run. All three scanners contributed uninterrupted visit sequences in each trial.

| Wi-Fi channel | Stagger 1 | Camp 1 | Camp 2 | Stagger 2 |
| ---: | ---: | ---: | ---: | ---: |
| 2 | 3.054 | 3.754 | 3.755 | 3.210 |
| 3 | 2.742 | 3.810 | 3.881 | 2.641 |
| 4 | 2.815 | 3.777 | 3.763 | 2.850 |
| 5 | 3.102 | 3.810 | 3.881 | 3.109 |
| 6 | 2.422 | 0.476 | 0.546 | 2.407 |
| 7 | 2.815 | 3.777 | 3.763 | 2.850 |
| 8 | 3.102 | 3.810 | 3.881 | 3.059 |
| 9 | 2.741 | 3.777 | 3.763 | 2.641 |
| 10 | 3.025 | 3.785 | 3.781 | 2.848 |
| 11 | 3.102 | 3.777 | 3.810 | 3.059 |
| 12 | 2.704 | 3.785 | 3.781 | 2.641 |
| 13 | 3.025 | 3.777 | 3.810 | 2.874 |
| 36 | 3.153 | 3.785 | 3.732 | 3.060 |
| 40 | 2.641 | 3.777 | 3.810 | 2.594 |
| 44 | 2.947 | 3.785 | 3.775 | 2.874 |
| 48 | 3.075 | 3.777 | 3.810 | 3.160 |
| 52 | 2.736 | 3.853 | 3.775 | 2.692 |
| 56 | 2.947 | 3.836 | 3.810 | 2.834 |
| 60 | 3.107 | 3.853 | 3.775 | 3.069 |
| 64 | 2.827 | 3.835 | 3.810 | 2.675 |
| 100 | 2.840 | 3.853 | 3.789 | 2.867 |
| 104 | 3.107 | 3.836 | 3.810 | 3.068 |
| 108 | 2.678 | 3.853 | 3.789 | 2.658 |
| 112 | 2.811 | 3.836 | 3.754 | 2.866 |
| 116 | 3.107 | 3.853 | 3.790 | 3.068 |
| 120 | 2.658 | 3.836 | 3.754 | 2.606 |
| 124 | 2.810 | 3.853 | 3.790 | 2.760 |
| 128 | 3.069 | 3.836 | 3.754 | 3.068 |
| 132 | 2.752 | 3.853 | 3.789 | 2.732 |
| 136 | 2.810 | 3.836 | 3.754 | 2.860 |
| 140 | 3.072 | 3.812 | 3.789 | 3.059 |
| 144 | 2.767 | 3.753 | 3.754 | 2.755 |
| 149 | 2.810 | 3.812 | 3.882 | 2.860 |
| 153 | 3.072 | 3.753 | 3.755 | 3.059 |
| 157 | 2.856 | 3.812 | 3.883 | 2.603 |
| 161 | 2.816 | 3.754 | 3.756 | 2.851 |
| 165 | 3.044 | 3.811 | 3.881 | 3.210 |

## Field gate

Use the ordinary handheld build for baseline segments and `lookout_camp_field`
for camping segments. The field build enables the camping policy without
the synthetic-fixture counters or display timing instrumentation. Use the same
ordinary blocking node firmware on all three scanners for both field segments.
A bench node with its own adaptive mode can select a different policy after
a power cycle. Confirm its startup mode before recording. Record
the candidate and the baseline on comparable route segments, with the same
antenna positions and a phone reference recording through both. While parked
before each segment, confirm recording, node count and the phone clock. Align
the logs to UTC and compare only the intersection of their recorded windows.
Preserve raw recordings privately and publish aggregate observations only.

Score unique sightings shared with the reference, reference-only sightings,
and late-channel sightings by band. A phone-only row is a discrepancy to
investigate. A known transmitter with a recorded on/off schedule is needed to
score actual missed appearances. Check per-node reporting gaps, loss and
recovery, and the last continuous recording interval. A clean stop or an intact
file alone does not establish continuous recording. Make the default decision
after reviewing detection gains alongside coverage on other channels.
