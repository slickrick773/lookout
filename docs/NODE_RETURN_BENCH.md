# Reporting scanner capture for overlapping-6-9-v1

Build with PlatformIO in `firmware/xiao_c5_node` using environment
`node_return_bench`. Host check: `make node-return-test`. The normal node
environment omits this witness. After each successful channel scan, it observes
the driver's returned AP records before the holding buffer. The node forwards
records and takes plans through the ordinary node link. Only the two scenario
prefixes, their matching primary/scan channels, and ordinals 0–19 count.

1. Stop both actors. On USB at 115200 baud send `ARM,1\n` (use a larger
   positive integer on subsequent runs). Wait for `NR1,1,1,1,0,0,0,0`.
   The capture starts on the next boot. A repeated READ retrieves its state.
2. Boot the scanner on battery. Keep it powered continuously for **at least
   five minutes plus ten seconds**. Start the actors **within the first two
   minutes**, after the handheld sees the scanner and its delivery capture is
   armed and clear. Both actors must expire and the forwarding queue must
   drain inside the scanner interval. Keep other transmitters using the same
   fixture identities silent throughout. Record the run ID with both actors'
   masks and the handheld capture; explicitly select this scanner or ensure
   it is the sole reporting scanner for the whole run.
3. After expiry and final delivery drain, freeze the handheld. Once the scanner
   interval has elapsed, move it back to USB. Send `READ\n`. The reply is
   `NR1,ok,run,state,mask6,mask9,visits6,visits9`, all unsigned decimal.
   State 0 is empty, 1 pending next boot, 2 capturing, 3 frozen, 4 interrupted.
   Visits count successful scan returns for the indicated channel. Bit n of
   each mask means ordinal n returned at least once. Set bits can be compared
   directly with the same actors' driver-accepted and handheld delivery masks.
4. Accept only ok=1, the expected run ID and state 3. A power cut during the
   capture yields state 4 after restart; discard the run. A storage error,
   missing readback, ambiguous scanner, or unknown actor timing also invalidates
   the paired result. ESP flash stores a single run record, written at arm,
   boot and expiry. Repeated reads and USB resets preserve a frozen record.
   Retrieve it before issuing another ARM or erasing flash. This witness
   measures returned AP records; it cannot count frames missed by the driver.

For a USB-tethered trial, use `START,<id>` in place of ARM. Wait for state 2 and growing visit counts on both channels before starting the actors. After expiry and drain send `FREEZE,<id>` and require state 3 for the same ID. A repeated START for the active ID or FREEZE for the frozen ID preserves the counts. The same five-minute deadline applies.
