# Settings

This is about the kit's settings screen and its example. Lookout's own settings are in `src/settings_app.h`: they are saved, they sound
(ALERT BEEP, KEY CLICK), and BOARD UPDATE is among them.

## Typed settings rows: `SettingsListScreen`

A scrolling page of settings, each drawn with the control that suits it:

| Kind | Looks like | A tap sends |
|---|---|---|
| Toggle | The word ON or OFF beside a switch | `action`, anywhere on the row |
| Choice | The current value and a mark that there are more | `action`, anywhere on the row |
| Step | A value between a minus and a plus button | `action` for minus, `action + 1` for plus; the rest of the row is quiet |
| Command | A button | `action`, anywhere on the row |
| Info | A value to read | nothing |

The application owns every value and decides what a tap does: flip, pick the
next value, open its own picker, ask for confirmation. The page has no footer,
so its rows run to the bottom, and it scrolls by dragging like a list. Put it
in a frame with tabs to group settings.

`HitList` now holds 32 regions (it was 24), enough for a full page of steppers
inside a tabbed frame.

## Example: `examples/common/settings_app.h`

Four tabs. Values that are acted on at once:

- **THEME** repaints with the next bundled palette.
- **BRIGHTNESS** steps by ten percent; the firmware sets the backlight.
- **ROTATION** turns the display and resizes the run loop.
- **TEXT SIZE** overrides the automatic size, or returns to it.
- **TIME ZONE** is for the dates and times on the screen. Files and the board's clock stay UTC.

Everything else (scan bands, dwell, BLE share, mode, auto log, alert minimum
and types, volume, key click, web UI) is a stored value for a product to act
on. VOLUME, on the DEVICE tab, steps by ten percent from full down to MUTE;
`volume()` and `keyClick()` hand both to a product with a speaker. The board
example does not make sound yet. A setting change
keeps input live, so a stepper can be tapped repeatedly. RESTORE asks first and
resets everything except which way up the screen is. Nothing is saved across a
restart: storage belongs to the product.

Not in the example yet: touch calibration, and OTA update.

## Evidence and limits

- Host: `tests/settings_test.cpp` checks each kind of row (parts, taps, a
  disabled row, label fit at three sizes) and drives the example through the
  run loop in both orientations: live theme, brightness limits, text size,
  rotation with a resize, tabs that keep their scroll position, and RESTORE
  with cancel.
- Every page uses plain names. There is no alternative set of branded names
  and no setting for one.

## BATTERY, on the handheld

Lookout's own page in SETTINGS for the battery in the handheld. The 4.3" board has none: Lookout sets no charging rate there.

| SIZE | For | Charges at |
|---|---|---|
| SMALL | Any battery whose maker allows 200 mA. If you cannot find out what yours allows, do not charge it here | 200 mA at most |
| LARGE | Only a battery of 3,000 mAh or more whose maker allows 400 mA. It asks before it takes this | 400 mA at most |

- It is SMALL until you change it: on a new board, after an update from a version without this page, and after RESTORE DEFAULTS. It also goes
  back to SMALL if Lookout cannot read what you picked.
- A change works at once and is kept through restarts and updates. The board cannot tell which battery it has: go back to SMALL **before** you
  fit a smaller one.
- **RESTART MAY BRING 400 MA** under SIZE means that SMALL is in use but could not be saved. Do not fit a smaller battery until that line is
  gone. Lookout tries again every ten seconds.
- CHARGES AT is what the power chip says it is set to. **NOT SET** means it did not take the rate, and Lookout tries again every ten seconds.
  If the line under it says UNPLUG USB, do that: it may be charging faster than it should. If it says TRYING AGAIN, it is charging slower than
  you asked, which does no harm. CHARGE MODE says CHARGE RATE NOT SET for both, so unplug the cable there too.
