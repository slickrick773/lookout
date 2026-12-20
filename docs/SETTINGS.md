# Settings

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
- Board, November 11, 2026: on one Waveshare C5 3.5 the owner confirmed that
  BRIGHTNESS changes the backlight, ROTATION turns the screen with taps still
  landing correctly, and THEME changes the colours at once. The other tabs
  were not reported on item by item. Nothing was measured.
- Every page uses plain names. There is no alternative set of branded names
  and no setting for one: the owner ruled that out.
