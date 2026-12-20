# Shire Air Mouse

![License: MIT](https://img.shields.io/badge/license-MIT-green.svg)
![Vibecoded with Claude Code](https://img.shields.io/badge/vibecoded-with%20Claude%20Code-8A63D2.svg)

A handheld Bluetooth air mouse and remote for a Linux home-theatre PC, with a
Lord-of-the-Rings Shire theme: leafy greens, elven leaf-brooch art and a hobbit door that
opens when it starts up and closes when it switches off.

This project is **vibecoded**: built by talking to an AI coding agent rather than writing
the code by hand ([more below](#how-it-was-made)).

- **Air mouse**: point and tilt to move the pointer (gyro), with physical left/right click
  switches and an Air on/off button
- **D-pad page**: swipe for arrow keys, tap for Enter, plus Back and Menu
- **Macros page**: one-tap shortcuts and media keys, edited from your phone over Wi-Fi
- **Workshop page**: Wi-Fi setup and PIN, the Bluetooth panel, pointer calibration and
  the theme switch
- **Pointer calibration**: a short guided tilt-and-turn, so pointing works on any board
- **Battery saving**: low-power Bluetooth, a sleeping screen panel, and a deep rest after
  20 minutes unused (a touch or any switch wakes it)
- **Light and dark themes**: Shire greens or dark Mirkwood, one tap on the Workshop page
- **Several computers**: pair up to four and switch between them on the screen; only the
  one you pick can connect
- Pairs as a normal Bluetooth keyboard + mouse + media remote, no software needed on the PC
- 3D-printable wand-style case (`case/`)

## Screenshots

Screenshots taken from the device itself (240 x 280 screen).

**Light: Shire**

![Air Mouse, D-pad and Macros pages in the light Shire theme](docs/images/day.png)

**Dark: Mirkwood**

![The same pages in the dark Mirkwood theme](docs/images/night.png)

**Start-up: through the hobbit door** (it plays in reverse when switching off)

![Start-up animation: the round green door opens and the view moves into the lamplit hall](docs/images/door_intro.png)

## Build your own

**[docs/BUILD.md](docs/BUILD.md)** walks through the whole build step by step: parts,
installing the free tools, uploading the firmware, pairing, printing the case, wiring,
assembly and troubleshooting. No AI tools or programming experience needed.

**Parts in short**

- Waveshare **ESP32-S3-Touch-LCD-1.69** (240x280 touch screen, motion sensor, battery charger)
- 3.7 V LiPo battery, up to 67 x 36 x 12 mm (a 3000 mAh cell fits)
- 3 Kailh Choc switches: Left click (GPIO 2), Right click (GPIO 17), Air (GPIO 18), each to GND
- 6 x M2 self-tapping screws, 6-10 mm, and a 3D printer for the case

**No build tools?** Download the ready-made firmware from the
[latest release](https://github.com/Guardian0flight/shire-htpc-remote/releases/latest) and flash it
from your browser: see [BUILD.md, section 5b](docs/BUILD.md#5b-or-flash-a-ready-made-firmware-file).

**Quick start** for those who already use [PlatformIO](https://platformio.org/):

```bash
git clone https://github.com/Guardian0flight/shire-htpc-remote.git
cd shire-htpc-remote
pio run -t upload
```

Then pair **Shire Air Mouse** from your computer's Bluetooth settings. Print the ready-made
STL files in [`case/out/`](case/out) (start with `fit_test_head.stl`).

## What's new

See **[CHANGELOG.md](CHANGELOG.md)** for what changed in each release.

## Make it your own

Colours, names, labels, animations and screen timings are all in a few
commented files.
See **[docs/CUSTOMIZING.md](docs/CUSTOMIZING.md)**.

## Case

A wand-shaped case in two parts that screw together, with the screen sitting flush on top.
It's a parametric [CadQuery](https://cadquery.readthedocs.io/) model,
[`case/case.py`](case/case.py), with STEP files for CAD programs and print-ready STL files in
[`case/out/`](case/out). See [BUILD.md](docs/BUILD.md#12-changing-the-case-design) to change it.

![Case views: the front with a hobbit-door arch around the screen, the back with an engraved leaf, and the inside of both halves](case/out/views.png)

## How it was made

This project is vibecoded. The firmware, the 3D case model, the docs and the release
automation were written by an AI coding agent
([Claude Code](https://claude.com/claude-code)), directed through conversation. The
author decided what to build and how it should look and feel, tested each change on the
real remote and case, and chose what to keep. The code wasn't written by hand.

What that means for you: everything here has been tested on the author's own remote,
but it is AI-written code from a hobby project. Read it before you rely on it, and expect
to find rough edges. Issues and pull requests are welcome. You don't need an AI agent to
build it yourself: [docs/BUILD.md](docs/BUILD.md) walks through every step by hand.

## License

The firmware, case model and artwork in this repository are released under the
**[MIT License](LICENSE)**: you're free to use, change, share and sell them, as long as you
keep the copyright notice.

The project is built with open-source libraries that keep their own licenses (LVGL, NimBLE,
ArduinoJson, the ESP32 Arduino core and others). See
**[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)** for the full list, and for what to
include if you share compiled firmware.

This is a fan-made project, not affiliated with or endorsed by the Tolkien Estate,
Middle-earth Enterprises or any film studio. Tolkien names are used only to describe the
theme; all artwork was drawn in code for this project.
