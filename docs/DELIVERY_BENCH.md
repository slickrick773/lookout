# Handheld delivery witness

Build the handheld with PlatformIO environment `lookout_delivery_bench`.
Ordinary builds omit this listener and the serial command handler.
The desk command is `make delivery-bench-test`.

For each new overlapping-6-9-v1 run, stop both transmitters and drain prior
scanner reports before arming. With NODES on and C reporting, send the
following ASCII commands to the handheld at 115200 baud, one per line.

| Command | Effect |
| --- | --- |
| `AUTO` | Arm and lock to the sole scanner with decoded network records in the last 15 seconds. Zero or multiple fresh reporters refuse arming. A different reporting scanner during the run invalidates the result; subsequent R/S return ok=0. |
| `Axxxxxx` | Replace the six hex digits with C's three-byte node ID in wire order. Clears both masks and arms. |
| `R` | Read current masks without changing state. |
| `S` | Freeze and read both masks. Subsequent reads retain this snapshot until the next arm or reboot. |

Wait for `DELIVERY,ok=1,armed=1,ch6=0,ch9=0` before starting either fixture.
After expiry, allow C to finish reporting its final sweep before sending S.
Require a successful frozen response. If a response is dropped, R reads the
state again. Re-arming during a run erases evidence. A reset, missed run
boundary or absent final snapshot makes the delivery result unknown.

The two decimal masks use bit 0 through bit 19 for the synthetic window
ordinals. Score only records decoded from the selected scanner. Duplicate
reports set the same bit. Observation occurs before staging and merge, so
this measures delivery to the handheld independently of table admission,
UI classification and alert generation. Serial output contains no identifiers.
