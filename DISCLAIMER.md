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

From the factory it only listens. It transmits when you turn PASSIVE SCAN off, turn on nodes or the phone
bridge, connect a Chameleon Ultra, or tap SEND to upload. A powered node calls for a handheld.
It asks for scan responses only on the handheld's instruction. It returns to passive scanning after
15 unanswered visits. On build 16 that took about 45 seconds once with the link switched off.
Powering off the handheld was desk-checked only. If its saved settings cannot be read at power-on it starts as from
the factory and writes nothing over them until they read again; most settings you touch meanwhile are kept as you set them. It has no jamming, no password guessing and no fake networks.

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
