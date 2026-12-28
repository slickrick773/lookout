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

- No alert does not mean nothing is there. It hears only Wi-Fi and Bluetooth, a few channels at a time.
- An alert is a match, not proof. Addresses and names are reused, changed and faked.
- Signal strength is not distance.
- If you think someone is tracking you, go somewhere safe and call the police. Don't rely on Lookout.

## What it sends

**A handheld** only listens from the factory. It transmits when you turn PASSIVE SCAN off, turn on NODES, SHARE POSITION or the
phone bridge, connect a Chameleon Ultra, or tap SEND to upload.

- **SHARE POSITION** says where the handheld is, and hands a 4.3" board the networks and devices it hears, for as long as it is on. It is
  not encrypted: anyone near with the right radio can read it.

**The 4.3" board** transmits from its first start, because NODES starts on there: it answers nodes and handhelds near it. It also
says each alert out loud by radio for the handhelds beside it, up to 24 times, with the address and name of what it found. That
is not encrypted either, and has no switch in this version.

**A powered node** calls for a handheld or a 4.3" board.
It asks for scan responses only on that board's instruction. It returns to passive scanning after
15 unanswered visits. On build 16 that took about 45 seconds once with the link switched off.
Powering off the handheld was desk-checked only. If its saved settings cannot be read at power-on it starts as from
the factory and writes nothing over them until they read again; most settings you touch meanwhile are kept as you set them. It has no jamming, no password guessing and no fake networks.

**Lookout boards do not check who is talking.** There is no pairing and no password between them. With NODES on, another board near
you, or somebody pretending to be one, can start or stop your handheld's recording. With SHARE POSITION on as well, another 4.3" board can take
your handheld as its node. Near other people's Lookout boards, look at REC now and then, or turn both off.

## What it keeps

Nearly everything is on the microSD card, unencrypted. The rest is in the board's own memory, also unencrypted:
your settings and the MINE list, up to 32 addresses of devices you marked as yours. The installer's backup file
holds a copy of that memory, so treat the backup like the board.

- **Recordings** hold where you went, when, and the devices heard there. Uploads may become public.
- **Captures** are off until you turn them on. They can include other people's traffic, so capture only where
  you have permission.
- **The keys file** holds your Wi-Fi password and upload keys. Take the card out before you part with the
  handheld.

## No warranty

Lookout is provided "as is", without warranty of any kind. The author does not condone illegal use and is not
liable for any claim, damage or legal trouble from using it, misusing it or not being able to use it. It is not
made, approved or endorsed by any company or service it names.

By downloading, building, installing or using Lookout, you accept this page and full responsibility for what
you do with it.
