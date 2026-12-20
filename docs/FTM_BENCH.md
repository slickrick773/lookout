# Ranging (FTM) test access point

A bench fixture, not a product build: `firmware/xiao_c5_ftm_peer` turns a spare
XIAO ESP32-C5 into one access point with a made-up name. It answers the one
question the handheld cannot answer alone: when the FACTS line counts no
network claiming ranging, is it because nothing in range claims it, or because
the scan never reports the claim.

Two environments, the same but for the claim:

- `ftm_peer`: name `BENCH-FTM-ON`, beacon says it answers ranging.
- `ftm_peer_off`: name `BENCH-FTM-OFF`, beacon does not. The control.

Both sit on channel 6. Nothing is meant to join: the passphrase is drawn at
start and never shown. Every ten seconds the board prints
`FTMPEER,build=,up=,channel=,responder=,stations=`, counts only.

## The check

1. Flash `ftm_peer` to the spare board and read `up=1,responder=1`.
2. On the handheld, wait for `BENCH-FTM-ON` in the network list. The FACTS
   line should count at least one network under `ftm=`, and that network's
   detail page should read RANGING: ANSWERS FTM.
3. Flash `ftm_peer_off`. `BENCH-FTM-OFF` should read RANGING: NO, and the
   count should fall back to what it was.
4. Put the board's own image back.

If step 2 counts nothing while the network is listed, the claim is being lost
between the beacon and the page, and the place to look is the scan in
Skateboard. If the board is one of the radio nodes, it is out of the node set
until step 4.

## What it does not show

The claim is read from the beacon. Nothing here asks for or measures a range.
