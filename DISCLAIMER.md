# Read this before you use Lookout

Lookout is for learning, for your own defense, and for security testing you are authorized to do. It is a
hobby project, not a safety device.

## Acceptable use

- **Get permission.** Capture traffic from, connect to or test only what is yours, or what its owner has
  given you written permission for.
- **Follow the law.** Rules on monitoring, wardriving and recording radio differ by place. In the United
  States they include the Computer Fraud and Abuse Act, wiretap laws and FCC rules. Knowing them is your job.
- **Leave people alone.** Don't use it to follow, expose or harass anyone, or to interfere with police,
  emergency crews or anyone's equipment.
- **Don't work it while you drive.**

## What it can't tell you

- No alert does not mean nothing is there. It hears only Wi-Fi and Bluetooth, a few channels at a time, and it
  warns of a mapped camera only where volunteers have mapped one and you have made the file.
- An alert is a match, not proof. Addresses and names are reused, changed and faked.
- Signal strength is not distance.
- If you think someone is tracking you, go somewhere safe and call the police. Don't rely on Lookout.

## What it sends

**A 3.5" handheld** only listens from the factory. It transmits when you turn PASSIVE SCAN off, turn on NODES, SHARE POSITION or the
phone bridge, connect a Chameleon Ultra, tap SEND to upload, press CHECK ONLINE or start a node update.

- **The phone bridge** (BRIDGES) does not check whose phone connects. While it is on, the first phone near to connect gets the list of networks and devices
  as they are heard, and no other can connect until it leaves. It is not told where you are. Switch BRIDGES off when you do not use it.
- **CHECK ONLINE**, on either handheld, joins your Wi-Fi and asks github.com for a newer version. **NODE UPDATE** makes a Wi-Fi network of its own, with a password, for as long as it runs.

- **SHARE POSITION** says where the 3.5" handheld is, and hands a 4.3" handheld the networks and devices it hears, for as long as it is on. Of a drone it hears that is also
  what the drone broadcasts about itself: where it is and where its pilot is. Between
  [paired boards](docs/PAIR_YOUR_BOARDS.md) it is encrypted. Without pairing, anyone near with the right radio can read it.

**The 4.3" handheld** transmits from its first start, because NODES starts on there: it answers nodes and 3.5" handhelds near it. It also
says each alert out loud by radio for the 3.5" handhelds beside it, up to 24 times, with the address and name of what it found. Paired,
only your own boards can read that. SEND ALERTS in SETTINGS, NODES + PHONE, PAIRING switches it off. Of a drone it told you of it also passes on what the
drone broadcasts about itself, which includes where it is and where its pilot is; the same switch stops that.

**A powered node** calls for a handheld of either size, and hands that board what it hears. Of a drone that includes where it is and where its
pilot is. Unless your boards are paired, anyone near with the right radio can read it.
It asks for scan responses only on that board's instruction. It returns to passive scanning after
15 unanswered visits.
Powering off the 3.5" handheld was desk-checked only. If its saved settings cannot be read at power-on it starts as from
the factory and writes nothing over them until they read again; most settings you touch meanwhile are kept as you set them. It has no jamming, no password guessing and no fake networks.

**An ESP32-S31-Zero node** calls out over Bluetooth while SKIMMER SEARCH is on, whatever PASSIVE SCAN says: it asks every Bluetooth Classic
device in range to answer, for about five seconds in every twelve, or without a rest while FIND is open on such a device, and then makes a short contact with each one that answered
without its name, to ask for it. It does not pair with them or log in. SKIMMER SEARCH is on from the start and only the board that has your nodes,
a handheld of either size, asks for it: SETTINGS, ALERTS there switches it off. The node then does as any other, and PASSIVE SCAN is heeded.

**Until you pair your boards they do not check who is talking.** Pair them: [how](docs/PAIR_YOUR_BOARDS.md). Unpaired, with NODES on, another board near
you, or somebody pretending to be one, can start or stop your 3.5" handheld's recording. With SHARE POSITION on as well, another 4.3" handheld can take
your 3.5" handheld as its node. Paired boards take none of that from a stranger. Two limits: while PAIRED ONLY is off, a stranger's board can still pose as a
node with no key and hand over made-up networks; and pairing does not hide that your boards are there, or stop jamming.

## What it keeps

Nearly everything is on the microSD card, unencrypted. The rest is in the board's own memory, also unencrypted:
your settings, the pairing key and the MINE list, up to 32 addresses of devices you marked as yours. The installer's backup file
holds a copy of that memory, so treat the backup like the board. Somebody who gets hold of a board can read the key out of it: make a
new key and pair the rest again.

- **Recordings** hold where you went, when, and the devices heard there. Uploads may become public.
- **Captures** are off until you turn them on. They can include other people's traffic, so capture only where
  you have permission.
- **The keys file** holds your Wi-Fi password and upload keys. Take the card out before you part with the
  3.5" handheld.

## No warranty

Lookout is provided "as is", without warranty of any kind. The author does not condone illegal use and is not
liable for any claim, damage or legal trouble from using it, misusing it or not being able to use it. It is not
made, approved or endorsed by any company or service it names.

By downloading, building, installing or using Lookout, you accept this page and full responsibility for what
you do with it.
