# Your own watch names

Tell Lookout which names to watch for. You write them in a small text file on the card. When one is heard, it alerts: **MY LIST**, HIGH, with a
beep if ALERT BEEP is on.

It works on the handheld and on the 4.3" board. Each reads its own card, so for two boards, put the same file on both cards.

## Make the file

1. Open a plain text editor: Notepad on Windows, or TextEdit on a Mac. In TextEdit, first choose **Format, Make Plain Text**.
2. Write one thing to watch for on each line. For example:

   ```
   # My list
   wifi=Smith Family 5G
   wifi=CPD-*
   ble=Joe's AirPods
   address=AA:BB:CC
   ```

3. Save it as `lookout_watch.txt`. If asked for an encoding, choose UTF-8.
4. Copy it to the card's top folder, not inside another folder.
5. Put the card in the board. It is read within a few seconds.

To change the list, change the file and put the card back in. To stop watching, delete the file.

## What each line means

| Line | Alerts on |
| --- | --- |
| `wifi=Smith Family 5G` | The Wi-Fi network with exactly that name, or a device asking for it |
| `wifi=CPD-*` | Every network whose name begins with `CPD-`. The star goes at the end and needs at least three characters before it |
| `ble=Joe's AirPods` | The Bluetooth device that calls itself that. A star works here too |
| `address=AA:BB:CC` | A Wi-Fi network, a Bluetooth device, or a device that asks for a network or is joined to one, whose address begins that way. Give three to six pairs; all six is one device |
| `# My list` | Nothing. It is a note to yourself. Put notes on their own line |

Capitals do not matter in the letters A to Z. An accented letter must be typed as the name has it: `CAFÉ` does not match `Café`. A straight and a
curly apostrophe are the same.

## Check that it was read

Open **SETTINGS, ALERTS** and go to the last row, **MY LIST**.

| It says | It means |
| --- | --- |
| `4, CODE 7FD8` | Four entries are being watched for. Two boards with the same list show the same code |
| `2 LINES NOT READ` | Two lines are not written in one of the ways above. The others work |
| `3 LEFT OUT, OVER 32` | The list holds 32. The last three are not watched for |
| `TOO LONG, READ IN PART` | The file is over 2,048 bytes. Shorten your notes |
| `TOO LONG, 2 BAD, 3 OVER` | The same, and in the part that was read two lines could not be read and three were left out. It says only what applies |
| `NO FILE` | The card is in, but there is no `lookout_watch.txt` in its top folder |
| `NO CARD` | No card has been in since the board started, so there is no list |
| `NOT READ`, or `CARD NOT READ, LIST KEPT` | The card did not answer. Take it out and put it back |

Taking the card out does not stop the list. A restart without the card does, and so does a card without the file.

## Good to know

- **Many phones, watches and earbuds send no name** that Lookout can hear, so a `ble=` line may never alert on them.
- **Many devices change their address** every few minutes. An `address=` line suits routers and cameras better than phones.
- **Leave your own home network off the list.** Your phone asks for it by name, and can set it off each time. MINE, in the alert's DETAILS,
  keeps a device quiet only while its address stays the same, and many phones ask under a new address each time.
- **A device asking for a network** is known by the first 12 characters of the name only.
- **A device joined to a network** (the CLIENTS page) is known by its address only, so a `wifi=` or `ble=` line does not find it. Its alert says WIFI CLIENT.
- **A name proves nothing.** Anyone can give a network or a device any name.
- **Lookout's own alerts come first.** The bar at the top of the screen shows one of yours when no other is waiting, and leaves it when one of
  Lookout's own comes. A short notice, such as NODE JOINED, takes the bar from it too, and yours comes back after, without a second sound,
  unless it was up four seconds. When several of yours come close together, the newest gets the bar. They are listed in ALERTS.
  Something Lookout alerts on anyway keeps its own place and time at the top when you list it too; it is then called MY LIST.
- **Where room runs out, yours go first.** ALERTS keeps 128 alerts of things no longer near, and a saved drive marks 32. When either is full,
  yours make room for Lookout's own.
- **With two boards, update both.** One on version 0.8 or older is not told of your matches by the other.
- **It can tell you again** when the thing comes back after two minutes away.
- **It never says that you met it before.** EARLIER, in an alert's DETAILS, is for what Lookout's own list tells.
- Switching off a kind of alert in SETTINGS, such as VEHICLES, does not switch off your own list.
- The file is not listed in FILES. Anyone who has the card can read it on a computer.
