# Vendor names from the card

`vendors.bin` is a phone book for devices. The first part of a device's address says which company made it; the file turns that number
into a name. With it on the card, VENDOR says a company. Without it, VENDOR says UNKNOWN, and scans and alerts work the same.

**The easy way:** get `lookout-VERSION-card.zip` from the release and unzip it on the computer. Copy the files inside its folder, not the
folder, to the card's top folder, put the card back and restart.
Do it for each board that has a card. A phone usually makes up its address, so it stays UNKNOWN: there is no company to look up.

The rest of this page is for making the file yourself.

A release's card pack (`tools/card_pack.py`, `lookout-VERSION-card.zip`) ships `vendors.bin` ready made with `vendors_notice.txt` beside it saying where the names come from; unzip it and copy the files inside its folder to the card's top folder, or have the flasher page put it there through the cable (its step 3, `docs/CARD_OVER_USB.md`). What follows is how to make the file yourself, for a newer registry.

From the Lookout checkout, export Wireshark's manufacturer table on the host
and build the card index:

```sh
tshark -G manuf > manuf.tsv
python3 tools/build_vendor_index.py manuf.tsv vendors.bin
```

Copy `vendors.bin` to the SD card root while the card is unmounted from
the 3.5" handheld. Reopen a device in Nearby, Probes, or Alerts. VENDOR shows
the Wireshark short name for the longest matching /36, /28 or /24 prefix.
Public unicast addresses are eligible. Random and locally administered
addresses, missing indexes and unknown assignments show UNKNOWN. BLE
MAKER ID remains the value advertised by the device. The 3.5" handheld reads the
whole index into external memory once the card is mounted (about half a
minute for 2.7 MB) and finds names there; until then, and if it does not
fit, it looks each one up on the card. The next card's index is read into
the same memory. A larger one does not fit there: restart the 3.5" handheld, and
it is asked for afresh. Regenerate the index to update the registry. The earlier 24-bit ChimeraBLE card file has
a different format.

Names come from the copy in memory once it is loaded, and from the card,
one lookup at a time for the open detail, before that or when the index
does not fit. Scans and watchlist decisions do not wait for either.
