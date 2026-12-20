# Customizing the Shire Air Mouse

Most of the look and wording lives in **three files**, so you can make the remote your own
without reading the rest of the code:

| File | What it controls |
|---|---|
| [`src/ui_theme.cpp`](../src/ui_theme.cpp) | The colour palettes: Shire (light) and Mirkwood (dark), or your own |
| [`src/ui_config.h`](../src/ui_config.h) | Which palettes the Theme button switches between, Bluetooth name, titles, labels, captions, brightness, sleep timers, animations on/off |
| [`src/ui_theme.h`](../src/ui_theme.h) | The hobbit-door scene colours (`DOOR_*`) and the list of palette fields |

After any change, rebuild and flash (board plugged in over USB-C):

```bash
~/.platformio/penv/bin/pio run -t upload
```

If the upload says the port is busy, close any serial monitor first.

---

## 1. Colours: light and dark

### Light and dark
The **Theme** button on the Workshop page switches between the light **Shire** palette and
the dark **Mirkwood** one. The remote remembers your choice.

In `src/ui_config.h`:

- `LIGHT_PALETTE` / `DARK_PALETTE`: the two palettes the button switches between.
- `START_DARK`: which one a brand-new remote starts with (0 = light, 1 = dark).

### Change a palette
Open `src/ui_theme.cpp`. Each line is one colour, named for **what it does**, as
`0xRRGGBB` hex (the same as web colours):

| Name | Used for |
|---|---|
| `bg_top`, `bg_bottom` | Screen background gradient |
| `title` | Page titles, the Wi-Fi PIN |
| `text`, `text_soft` | Normal text, hints |
| `text_warn` | Low-battery warning |
| `panel`, `panel_pressed`, `border` | Pill buttons, swipe pad, their outlines |
| `button`, `button_pressed`, `text_on_button` | Round doors, macro tiles, Air ON, page dots |
| `door_caption` | "Left"/"Right" on the round doors |
| `active` | Outline of anything switched on or being touched |
| `accent` | Thin outlines, swipe-pad arrows, divider line |
| `leaf`, `leaf_deep` | Faint leaves in the corners |
| `metal`, `metal_dark` | Silver on the leaf brooches |
| `enamel`, `enamel_light` | Green enamel on the leaf brooches |
| `lamp_waiting`, `lamp_waiting_lt` | Small title brooch while not connected |

Keep the lines in order: the `/* name */` comment says which colour each one is.

### Make your own palette
1. Copy the whole `PALETTE_MIRKWOOD` block in `src/ui_theme.cpp` and rename it,
   e.g. `PALETTE_RIVENDELL` (and its `"Mirkwood"` name string).
2. In `src/ui_theme.h`, add `extern const UiPalette PALETTE_RIVENDELL;` next to the others.
3. In `src/ui_config.h`, set it as `LIGHT_PALETTE` or `DARK_PALETTE`.

### Switch palettes over USB
Over USB serial (115200 baud): `theme light` or `theme dark` (the same as the button).

**Tips**
- Keep text and its background far apart in brightness, or it is hard to read on a small screen.
- The screen shows 16-bit colour: two shades that differ only slightly may look identical.
- Want gold brooches instead of silver? Change `metal` / `metal_dark` only.
- The hobbit-door start-up scene keeps its own colours (`DOOR_*` in `src/ui_theme.h`).

## 2. Change names, words and timings

Everything in `src/ui_config.h` is a plain setting with a comment:

- **`DEVICE_NAME`**: the name the computer shows when pairing. If you change it after pairing,
  remove the remote in the computer's Bluetooth settings and pair again.
- **`SHOW_INTRO` / `SHOW_OUTRO`**: set to `0` to skip the hobbit-door animations.
- **`INTRO_CAPTION` / `OUTRO_CAPTION`**: text under the door (about 16 letters fit).
- **Titles and labels**: page titles about 12 letters, button labels about 6.
- **Brightness and sleep**: `SCREEN_BRIGHTNESS` (0-255), dim level, and seconds before
  dimming / switching the screen off.
- **`REST_AFTER_MIN`**: minutes with no touch, no switch and no movement before the remote
  goes into deep rest to save the battery (default 20). A touch or any switch wakes it in a
  few seconds. `0` turns deep rest off.
- **`PAGE_WRAP_SLIDE_MS`**: how long the slide takes when you swipe past the last page.

## 3. Change the macro buttons (no code needed)

The Macros page is edited from your phone:

1. Open the **Workshop** page on the remote and switch Wi-Fi on.
2. Join the Wi-Fi network shown on screen, or open `http://airmouse.local` if the remote
   is already on your home Wi-Fi.
3. Enter the PIN from the screen, then add, rename, reorder or delete macros.

Each macro is a list of steps:

| Step | Does |
|---|---|
| `key:ctrl+alt+t` | Key combo. Modifiers: `ctrl` `shift` `alt` `super` |
| `key:f`, `key:esc`, `key:f11`, `key:up` | A single key |
| `media:vol_up` | Media key: `play_pause` `next` `prev` `stop` `vol_up` `vol_down` `mute` `fast_forward` `rewind` |
| `text:hello` | Types text (US keyboard layout) |
| `delay:300` | Waits, in milliseconds |

A macro that is a single `key:` or `media:` step can be **held** like a real key
(e.g. hold Vol + to keep turning it up). The first-boot defaults are in `src/macros.cpp`.

## 4. Going further (code changes)

- **Leaf-brooch art**: drawn in `src/leaf_art.cpp`. `add_corner_sprigs()` places the corner
  decorations on every page (called from `ui_build()` in `src/ui.cpp`); remove that call for
  plain pages.
- **Hobbit-door scene**: `src/hobbit_door.cpp`. The timeline is in `intro_at()` /
  `outro_at()` (times in milliseconds); the drawing is in `draw_background()` and `draw_scene()`.
- **Pages**: each page is its own file, `src/ui_*.cpp`, built from the shared widgets in
  `src/ui_widgets.cpp` (`make_page_title`, `make_oak_button`, round doors).
- **Swipe-pad feel**: the constants at the top of `src/ui_dpad.cpp` (`STEP_PX` = finger travel
  per arrow press, repeat delay and rate).
- **Air-mouse feel**: the pointer directions are learned by **Workshop → Pointer** (the
  calibration). Speed and directions can also be changed live over USB serial with
  `speed N`, `swap`, `invx`, `invy` (115200 baud), and are remembered. The tuning constants
  (dead zone, smoothing, gain curve) are at the top of `src/air_mouse.cpp`.
- **Battery**: the power settings (processor speed with the screen off, Bluetooth transmit
  power and connection timing) are at the top of `src/power.cpp` and `src/ble_hid.cpp`.
- **Buttons / pins**: `src/board_pins.h`.

### Checking a change without the board in your hand
With the board on USB, send `shot` over serial to get a screenshot of the screen (see
`CLAUDE.md` for the format), and `page N` to jump to a page first.

## 5. The case

The 3D-printable case is `case/case.py` (CadQuery). Every measurement is a named constant at
the top of the file, with a comment saying what it is. See the project README for how to
rebuild the STEP/STL files.
