# Security

## Report a hole privately

Please do not open a public issue for one. Use **[Report a vulnerability](https://github.com/slickrick773/lookout/security/advisories/new)**
(the Security tab, Advisories). Only the maintainer sees it.

Say which version and which board, what somebody could do with it, and how to see it happen. Leave out real device addresses, places,
captures and keys: made-up ones do.

This is one person's hobby project, so there is no promised reply time and no reward. You are credited in the release notes if you want to be.

## Which versions

Fixes go into the next release. Older releases do not get them: [update](README.md#updating-the-handheld).

## What matters most

- An update that installs without Lookout's signature, or the wrong board's.
- A frame, a network name or a Bluetooth report from the air that crashes a board, writes past its room or changes what it does.
- A stranger's board giving orders to paired ones, or reading what they say to each other.
- The pairing key, Wi-Fi password or upload keys leaving the board or its card in a way the documents do not say.
- A file on the card, or an answer from a website, that does any of these.
- The [flasher](https://slickrick773.github.io/lookout/) writing something other than what it says.

## Known limits

These are written down already, so they need no report:

- Boards that are not paired do not check who is talking, and what they send can be read. [Pair them](docs/PAIR_YOUR_BOARDS.md).
- Somebody holding a board can read its settings and pairing key. The card is not encrypted. The flasher's backup holds the same as the board.
- Any address or name on the air can be faked, so an alert is a match and not proof. Jamming is not prevented.

[What Lookout sends and keeps](DISCLAIMER.md#what-it-sends) has all of it.

## Trying it out

Test only on boards that are yours, away from other people's.
