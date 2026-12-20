# Building your own Shire Air Mouse

A step-by-step guide, from parts to a working remote. No AI tools needed: everything is
done with free software and normal maker tools.

> **Just want to flash it?** Skip sections 2-5: download the ready-made firmware and flash
> it from your browser, see [section 5b](#5b-or-flash-a-ready-made-firmware-file).

**Contents**

1. [What you need](#1-what-you-need)
2. [Install PlatformIO](#2-install-platformio)
3. [Get the code](#3-get-the-code)
4. [Before you build: a few settings](#4-before-you-build-a-few-settings)
5. [Build and upload the firmware](#5-build-and-upload-the-firmware)
   (or [5b. flash a ready-made firmware file](#5b-or-flash-a-ready-made-firmware-file))
6. [Pair it with your computer](#6-pair-it-with-your-computer)
7. [Print the case](#7-print-the-case)
8. [Wire and assemble](#8-wire-and-assemble)
9. [Using it](#9-using-it)
10. [Fine-tuning over USB](#10-fine-tuning-over-usb)
11. [Troubleshooting](#11-troubleshooting)
12. [Changing the case design](#12-changing-the-case-design)

---

## 1. What you need

**Electronics**

| Part | Notes |
|---|---|
| Waveshare **ESP32-S3-Touch-LCD-1.69** | The 240 x 280 touch-screen version with the 8 MB PSRAM (most boards sold now). It has the motion sensor, battery charger and clock chip built in. |
| 3.7 V single-cell LiPo battery | Up to 67 x 36 x 12 mm fits the case (a 3000 mAh MakerFocus cell was used). Its plug must match the board's battery socket, with the **red wire to +**: check before plugging in. |
| 3 x Kailh **Choc** (low-profile, v1) switches | Left click, right click and Air on/off. Plus 3 Choc keycaps. |
| Thin hook-up wire | About 30 cm. |
| USB-C data cable | Some cables only charge; you need one that carries data. |

**For the case**

| Part | Notes |
|---|---|
| 3D printer and PLA or PETG | Two parts, about 35 cm³ of plastic in total. |
| 6 x M2 screws | Self-tapping pan head, 6 to 10 mm long (10 mm holds best). |
| Thin double-sided tape | Optional, to hold the screen glass in its recess. |

**Tools**: soldering iron, a computer (Linux, Windows or macOS) to build and upload the
firmware, and a paperclip for the BOOT and RST pin holes in the case.

## 2. Install PlatformIO

[PlatformIO](https://platformio.org/) is the free build tool that compiles the firmware and
uploads it to the board. It downloads the right compiler and all the libraries by itself.
Pick **one** of these:

### Option A: Visual Studio Code (easiest, any operating system)
1. Install [Visual Studio Code](https://code.visualstudio.com/).
2. Open the Extensions panel, search for **PlatformIO IDE** and install it.
3. Restart VS Code when it asks. The PlatformIO icon (an ant head) appears in the left bar.

### Option B: command line
If you have Python 3, install with `pipx`:

```bash
pipx install platformio
```

or with PlatformIO's own installer (see the
[installation guide](https://docs.platformio.org/en/latest/core/installation/index.html)),
which puts the `pio` command in `~/.platformio/penv/bin/`.

**Linux only**: give your user access to USB serial devices, then log out and back in.

```bash
sudo usermod -aG dialout $USER     # Debian, Ubuntu, Fedora, Raspberry Pi OS
sudo usermod -aG uucp $USER        # Arch, Manjaro, CachyOS
```

PlatformIO also recommends installing its
[udev rules](https://docs.platformio.org/en/latest/core/installation/udev-rules.html).

## 3. Get the code

With Git:

```bash
git clone https://github.com/Guardian0flight/shire-htpc-remote.git
cd shire-htpc-remote
```

Or, without Git: on the GitHub page click **Code → Download ZIP** and unzip it.

In VS Code, use **File → Open Folder** and pick the `shire-htpc-remote` folder (the one that
contains `platformio.ini`). PlatformIO recognises it as a project.

## 4. Before you build: a few settings

Open `src/ui_config.h` in any text editor. Everything is optional, but set these to suit you:

- **`DEVICE_NAME`**: the name your computer shows when pairing.

Older boards only: if your board is an early one **without** 8 MB PSRAM, open
`src/board_pins.h` and change `#define BOARD_REV_OLD 0` to `1`.

To change colours, words and more, see [CUSTOMIZING.md](CUSTOMIZING.md). You can do that
any time later and simply upload again.

## 5. Build and upload the firmware

1. Plug the board into your computer with the USB-C cable.
2. Build and upload:
   - **VS Code**: click the **→ (Upload)** arrow in the blue bar at the bottom of the window.
   - **Command line**, inside the `shire-htpc-remote` folder:

     ```bash
     pio run -t upload
     ```

     (If `pio` isn't found, use `~/.platformio/penv/bin/pio` instead.)
3. The **first** build downloads the compiler and libraries, which takes a few minutes.
   Later builds take about 15 seconds.
4. When it says `SUCCESS`, the board restarts and plays the hobbit-door animation.

If the upload fails, see [Troubleshooting](#11-troubleshooting).

## 5b. Or: flash a ready-made firmware file

No building needed. Each [release](https://github.com/Guardian0flight/shire-htpc-remote/releases)
has a one-file firmware image, built by GitHub from the source code.

What you get with it: the default settings, so the Bluetooth name is *Shire Air Mouse*.
For other changes, build it yourself (sections 2-5). It's for current boards with 8 MB PSRAM.

1. From the [latest release](https://github.com/Guardian0flight/shire-htpc-remote/releases/latest),
   download `shire-air-mouse-<version>.bin`.
2. Open **[Espressif's web flasher](https://espressif.github.io/esptool-js/)** in
   **Chrome or Edge** (other browsers can't talk to USB devices).
3. Plug the board in with a USB-C data cable and click **Connect**. Pick the board's port
   (often called *USB JTAG/serial debug unit*).
4. Under **Program**, set **Flash Address** to `0x0`, choose the `.bin` file, and click
   **Program**. It takes about a minute.
5. Press the board's **RST** button. The hobbit door opens.

Flashing this way **resets saved settings**: speed, theme, saved Wi-Fi and Bluetooth
pairings. Remove the old *Shire Air Mouse* from your computer's Bluetooth list and pair
again (section 6). Your macros are kept.

**From the command line instead** (any system with Python):

```bash
pip install esptool
python -m esptool --chip esp32s3 write_flash 0x0 shire-air-mouse-v1.0.0.bin
```

**Checking the download (optional)**: compare the file's SHA-256 with `SHA256SUMS.txt`
from the release, e.g. `sha256sum -c SHA256SUMS.txt` on Linux, `shasum -a 256 <file>` on
macOS, or `certutil -hashfile <file> SHA256` on Windows.

If the web flasher can't connect, put the board in upload mode by hand: hold **BOOT**,
tap **RST**, release **BOOT**, and click Connect again.

## 6. Pair it with your computer

The remote is a normal Bluetooth keyboard + mouse + media remote: no software or driver
is needed on the computer.

**Linux desktop**: open **Settings → Bluetooth**, pick **Shire Air Mouse** and pair. The
Air Mouse page then says **Connected**.

**Linux from a terminal** (handy on a media PC without a desktop):

```bash
bluetoothctl
scan on                      # wait until "Shire Air Mouse" appears, note its address
pair XX:XX:XX:XX:XX:XX
trust XX:XX:XX:XX:XX:XX      # so it reconnects by itself
connect XX:XX:XX:XX:XX:XX
quit
```

**More than one computer.** The remote remembers up to four computers and talks to one
at a time. To add another, open **Workshop → Bluetooth** on the remote and tap **Pair
new**: for 60 seconds only a computer it doesn't know yet can connect, so pair it from
that computer as above. To switch, open **Workshop → Bluetooth** and tap the computer you
want (they are numbered in the order you paired them). The others can't connect until
you pick them again. Hold a computer's entry for two seconds to forget it.

It was made for Linux. Windows, macOS and Android should also accept it as a standard
Bluetooth keyboard and mouse, but they haven't been tested, and some macros (like
**Home**, which presses the Super key) are Linux-desktop shortcuts.

## 7. Print the case

The ready-to-print files are in [`case/out/`](../case/out). They are already turned the
right way up for printing.

| File | What it is |
|---|---|
| `fit_test_head.stl` | Just the screen end of the front shell. **Print this first** (quick) and check the board drops into the screen hole and the side buttons line up. |
| `air_mouse_case_top.stl` | Front shell, printed face-down. |
| `air_mouse_case_tray.stl` | Back cover, printed back-down. |
| `*.step` | The same parts for CAD programs (Onshape, Fusion, FreeCAD), if you want to change them. |

Suggested settings: PLA or PETG, 0.2 mm layers, 3 walls, 15-20 % infill. The parts are
designed to print without supports.

## 8. Wire and assemble

**Wiring the switches.** Each Choc switch has two pins: solder one to its GPIO pad on the
board and the other to GND (all three can share one GND wire).

| Switch | Board pin |
|---|---|
| Left click | GPIO 2 |
| Right click | GPIO 17 |
| Air on/off | GPIO 18 |
| All three, other pin | GND |

Check the wiring before closing the case: with the board on USB, open the serial monitor
(section 10) and type `btn`; each switch should show `down` while you hold it.

**Assembly**

1. Snap the three Choc switches into the square holes in the front shell from the front,
   and put the keycaps on.
2. From the front, lower the board through the screen opening, back first, until the
   screen glass rests in the shallow recess on the front face (the USB-C port lines up with
   the hole in the side). A few strips of thin double-sided tape in the recess hold the
   glass in place.
3. Plug in the battery and lay it in the handle end, below the switches.
4. Fit the back cover (its lip seats into the front shell) and fasten it with the
   6 M2 screws. Tighten them only until snug: they cut their own thread in the plastic.

**The buttons on the side**

- **PWR** (the flexible tab): press to switch on. Once on, a short press turns the screen
  off or on, and holding it for 2 seconds then releasing switches the remote off.
- **BOOT** and **RST** (small holes): press with a paperclip. BOOT also toggles the air
  mouse; RST restarts the board.

## 9. Using it

The screen has four pages; swipe left or right to move between them (it wraps around).

- **Air Mouse**: press the **Air** switch (or the on-screen button), hold the remote still
  for a moment while it says *Hold still...*, then point and tilt to move the pointer.
  The round doors and the side switches click; hold to drag. **−/+** set the speed.
  The first time, the remote walks you through a short **pointer calibration** (below).
- **D-pad**: swipe on the pad for arrow keys (hold for repeat), tap for Enter. **Back**
  sends Esc and **Menu** opens context menus.
- **Macros**: one tap for media keys and shortcuts.
- **Workshop**: Wi-Fi for editing macros from your phone; **Bluetooth** to pair, switch or
  forget computers (section 6); **Pointer** to calibrate the pointer; **Theme** to switch
  between light and dark.

**Pointer calibration**

The motion chip doesn't sit the same way on every board, so the remote learns which way
its tip tilts and turns. Open **Workshop → Pointer** (it also opens by itself the first
time you switch Air on) and follow the screen: hold still, tilt the tip up, tilt it down,
then turn it left. Move about a quarter turn each time and pause for a moment. It saves
the result when it finishes. Cancel keeps the old settings.

**Battery**

- With the screen off the remote slows down and sleeps between Bluetooth messages, so it
  still points and clicks at once.
- After 20 minutes with no touch, no switch and no movement it goes into **deep rest**.
  A touch or any switch wakes it in a few seconds, back where you left it. The time is
  `REST_AFTER_MIN` in `src/ui_config.h`.
- To charge faster, switch it off (hold **PWR**) while it is plugged in.
- The battery charges at a rate set by the board's charger chip, so a large battery takes
  a few hours. Right after charging, the percentage drops quickly at first; that's the
  voltage settling, not the battery draining.

**Editing macros from your phone**

1. On the **Workshop** page, tap **Wi-Fi: OFF**.
2. The first time, the remote makes its own Wi-Fi network called
   **Shire-AirMouse-Setup**, with the password shown on its screen. Join it from your
   phone; a sign-in page opens (or open the address shown on the screen).
3. Choose your home Wi-Fi and enter its password. The remote remembers it.
4. From then on, tapping **Wi-Fi** joins your home Wi-Fi. On your phone (on the same
   Wi-Fi) open **http://airmouse.local** or the address on the screen, and enter the PIN
   shown on the remote.
5. Wi-Fi turns itself off after 15 minutes unused, to save battery.

## 10. Fine-tuning over USB

With the board plugged in, open a serial monitor at 115200 baud:

```bash
pio device monitor --dtr 1 --rts 0
```

(VS Code: the **plug** icon in the bottom bar.) Type a command and press Enter:

| Command | Does |
|---|---|
| `speed N` | Air-mouse speed, 1 to 9 (5 is normal) |
| `calibrate` | Open the pointer calibration (same as **Workshop → Pointer**) |
| `swap`, `invx`, `invy` | Swap the axes or reverse a direction by hand |
| `cfg` | Show the speed and pointer settings |
| `btn` | Show the state of each switch (for checking wiring) |
| `theme light` / `theme dark` | Same as the Theme button |
| `bt` | List the paired computers and which one is in use |
| `macros`, `macros reset` | Show the macros, or go back to the default set |
| `wifi on` / `wifi off` | Same as the Workshop button |
| `version` | Show the firmware version |
| `rest` | Show when deep rest will start, and what's keeping the remote awake |
| `batlog`, `batlog clear` | Show the battery log (voltage every 5 minutes, plus deep rest and wake-ups, for about a week), or empty it |

Settings you change this way are remembered. Every few seconds the monitor also prints a
`[status]` line with the connection, battery and screen state.

## 11. Troubleshooting

| Problem | Try |
|---|---|
| Upload says *port busy* or *device reports readiness to read but returned no data* | Close any serial monitor that has the board open, then upload again. |
| Upload can't find or connect to the board | Try another USB cable (some only charge). Then put the board in upload mode by hand: hold **BOOT**, tap **RST**, release **BOOT**, and upload again. Press **RST** afterwards. |
| Screen stays black after an upload | Press **RST** once. |
| Linux: *permission denied* on `/dev/ttyACM0` | Add yourself to `dialout` or `uucp` (section 2) and log out and back in. |
| Pointer drifts | Turn Air off and on again and keep the remote still while it says *Hold still...*. |
| Pointer moves the wrong way, or only left/right | Run **Workshop → Pointer** (section 9). |
| Battery runs down fast | Type `batlog` in the serial monitor to see how fast the voltage drops, and `rest` to see what keeps the remote from resting. |
| Computer doesn't see the remote | If the remote is already paired with another computer, open **Workshop → Bluetooth → Pair new** first. Remove any old **Shire Air Mouse** entry from the computer's Bluetooth list and pair again. |
| Remote won't connect to a computer it was paired with | Open **Workshop → Bluetooth** and tap that computer: only the selected one can connect. |
| A computer that was paired before won't pair again | On the remote, hold its entry in **Workshop → Bluetooth** to forget it, then pair it with **Pair new**. |
| A switch doesn't work | Type `btn` in the serial monitor while holding it. No change means a wiring problem. |

## 12. Changing the case design

The case is a parametric model, [`case/case.py`](../case/case.py), written with
[CadQuery](https://cadquery.readthedocs.io/) (free, Python). Every measurement is a named
constant at the top of the file. To change it and make new STL and STEP files, you need
Python 3:

```bash
python3 -m venv case/.venv
case/.venv/bin/pip install cadquery matplotlib
case/.venv/bin/python case/case.py              # writes case/out/*.step and *.stl
case/.venv/bin/python case/render.py case/out   # preview images in case/out/
```

On Windows use `case\.venv\Scripts\python` instead of `case/.venv/bin/python`.

You can also import the STEP files into any CAD program and edit them there.
