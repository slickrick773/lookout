# Vendor names from the card

From the Lookout checkout, export Wireshark's manufacturer table on the host
and build the card index:

```sh
tshark -G manuf > manuf.tsv
python3 tools/build_vendor_index.py manuf.tsv vendors.bin
```

Copy `vendors.bin` to the SD card root while the card is unmounted from
the handheld. Reopen a device in Nearby, Probes, or Alerts. VENDOR shows
the Wireshark short name for the longest matching /36, /28 or /24 prefix.
Public unicast addresses are eligible. Random and locally administered
addresses, missing indexes and unknown assignments show UNKNOWN. BLE
MAKER ID remains the value advertised by the device. The handheld reads the
whole index into external memory once the card is mounted (about half a
minute for 2.7 MB) and finds names there; until then, and if it does not
fit, it looks each one up on the card. Regenerate the
index to update the registry. The earlier 24-bit ChimeraBLE card file has
a different format.

Names come from the copy in memory once it is loaded, and from the card,
one lookup at a time for the open detail, before that or when the index
does not fit. Scans and watchlist decisions do not wait for either.
