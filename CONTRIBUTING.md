# Sending a change

Pull requests are welcome, and so are bug reports. For a security hole, read [SECURITY.md](SECURITY.md) first.

## Before you start

Open an issue for anything bigger than a small fix, so that two people do not build the same thing. Say so too if it changes what Lookout alerts on, saves
or sends: that is the maintainer's call.

## You do not need a board

The detector and the pages are in `src/`, with no board in them, and run on a Mac or on Linux:

```sh
make test
```

[What to install, and how to build for a board](README.md#build-it). One test alone is `make NAME-test`, such as `make finder-test`.

| You want to change | Look in |
| --- | --- |
| What is on the watch list, and why | `src/`, and [the list explained](docs/DETECTION_COVERAGE.md) |
| A page | `src/*_app.h`, and [how one is put together](docs/SECTIONS.md) |
| Screens, tables, radio frames | `kit/` |
| What only a board can do | `firmware/` |
| The flasher page | `web/flasher/` |
| Maps, makers' names, pairing by cable | `tools/` |

## What a change needs

- **Its own test,** where it can be tested without a board. `make test` passes.
- **Nothing real from the air.** No real device addresses, network names, places, captures or keys, in code, tests, pictures or messages. Tests use made-up
  names, addresses that start with `02:`, and places near 0.5, 0.5.
- **A source for a new entry on the watch list:** the maker's address block in the IEEE registry, a public document, or your own device. Say what else could match it.
- **The same on both screens,** the handheld and the 4.3" board, or a line that says what is missing on one.
- **Plain claims.** Say which board you tried it on, or that you did not.
- **One thing at a time.** Smaller is read sooner.

A change under `kit/` is fine: say so, and it gets carried into the kit it comes from.

By sending a change you agree to it going out under the project's [licence](LICENSE), with the additional permission at the end of the
[README](README.md#disclaimer-and-licences).
