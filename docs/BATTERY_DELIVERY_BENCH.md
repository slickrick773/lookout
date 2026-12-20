# Handheld delivery capture on battery

Build the handheld environment `lookout_battery_delivery_bench`. The receiver
enables the node radio in RAM regardless of the saved preference. Use HD1's
nodesOn field for radio status. The release environment omits this capture.
Run `make battery-delivery-test` for the host checks.

At 115200 baud send one ASCII command per line. Actors must be idle while
arming. Send `ARM,<id>,<scanner>` using an increasing positive 32-bit decimal
ID and six hexadecimal digits for the scanner's three-byte node ID in wire
order. The receiver acknowledges only after storing the record. Send
`START,<id>` on USB. Wait for active status and use READ to confirm that the
selected scanner's decoded report count advances. START requires Nodes up.
Removing the cable must leave the handheld running on its own battery.

Start the actors promptly, stop both and allow the scanner's forwarding queue
to drain inside the five-minute capture. Keep the handheld powered for at
least 310 seconds after START before reconnecting USB. Retrieve with READ.
If USB remains attached, END,<id> can finish early after the drain. Repeated
READ returns the frozen snapshot. ARM alone does not start a timer.

Reply: `HD1,ok,id,status,mask6,mask9,reports,firstMs,lastMs,nodesOn`.
All numbers are unsigned decimal. Status is empty (0), armed (1), active (2),
finished with reports (3), interrupted (4), or expired/ended without reports
(5). Each mask has one bit per synthetic target window, ordinals 0–19.
Reports counts nonempty decoded network report frames from the exact scanner
during the active interval, once per frame. Hellos, other senders and earlier
reports do not count. First and last times are elapsed milliseconds since
START. Keep the observed actor start/stop offsets for comparison: even a
finished run with one report does not establish continuous coverage. Compare
window masks only for the matching run and scanner, with the actors' entire
schedule and drain inside the capture.

The bench saves its state at ARM, START, finish and at five-second checkpoints
while active, outside the radio callback. A reboot while active marks the
saved checkpoint interrupted. Its positives are a lower bound; missing bits
are unknown. Status 5, a wrong ID, missing readback or ok=0 cannot establish
zero deliveries. A healthy run may have two zero masks and positive report
count. This measures network records decoded before handheld staging and
merge. It cannot establish that a row reached the screen.
