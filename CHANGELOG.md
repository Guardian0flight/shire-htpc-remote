# Changelog

What changed in each release of the Shire Air Mouse firmware. Ready-to-flash files for
every version are on the [Releases page](https://github.com/Guardian0flight/shire-htpc-remote/releases).

Versions are numbered *major.minor.fix*: a new minor number adds or changes features, a
new fix number only fixes things.

## [Unreleased]

## [1.3.0] - 2026-12-21

### Added
- **Pointer calibration.** **Workshop → Pointer** walks you through holding still,
  tilting the tip up and down, and turning it left, so pointing works however the motion
  chip sits on the board. Fixes a remote that moves left and right but not up and down.
  A board that has never been calibrated offers it the first time Air is switched on.
- **Deep rest.** After 20 minutes with no touch, no switch and no movement, the remote
  sleeps deeply. A touch or any switch wakes it in a few seconds, back on the same page.
  The time is `REST_AFTER_MIN` in `ui_config.h` (0 turns it off).
- **Battery log**: the serial command `batlog` shows the battery voltage every 5 minutes
  for about a week, to see how fast it drains. `rest` shows what keeps the remote awake.

### Changed
- **Longer battery life.** Bluetooth now skips idle message slots while still sending
  clicks and movement at once, and uses less transmit power (+3 dBm instead of +9).
  With the screen off, the screen panel sleeps and the processor slows down.
- The Workshop page has two rows of buttons: **Bluetooth** and **Pointer**, then
  **Theme**.

## [1.2.0] - 2026-12-16

### Added
- **Switch between computers on the screen.** Open **Workshop → Bluetooth** to see the
  paired computers (Computer 1, 2, ... up to four):
  - Tap one to switch to it. Only the selected computer can connect, so another paired
    computer nearby can't take over the remote.
  - **Pair new** gives 60 seconds in which only a computer the remote doesn't know yet
    can pair. The computer in use is put on hold meanwhile, and **Cancel** hands it
    straight back.
  - Hold a computer for two seconds to forget it.
- **Theme** button on the Workshop page to switch between the light (Shire) and dark
  (Mirkwood) colours. The remote remembers the choice.
- Serial commands: `theme light` / `theme dark`, `bt` (list paired computers),
  `bt renumber`, and `tap`, `hold`, `swipe` and `where` for testing the touch screen
  without a finger.

### Changed
- **Page swiping is much easier.**
  - A quarter-screen drag or a quick short flick turns the page.
  - Swipes that start on macro tiles and most buttons turn the page too.
  - The touch screen is now read every 10 ms, even while a page is sliding, so quick
    flicks are no longer missed.
- Single-key macro tiles (Vol +, Close, ...) press their key only once the finger rests
  on them for a moment, so swiping or dragging across the tiles never sends a key. A
  quick tap still sends one keypress, and holding still repeats.
- The day/night switching from 1.0.0 and 1.1.0 is replaced by the Theme button. The
  remote no longer joins Wi-Fi at start-up to fetch the time.

### Removed
- The **Day and night** location card on the Workshop web page, and its
  `/api/location` and `/api/time` requests.
- The `clock` and `theme day|night|auto` serial commands.

### Fixed
- Scrolling a long macro list with a finger that started on a Vol + or Vol − tile could
  leave the key held down.
- The remote's storage for paired computers' settings was too small for three
  computers, so pairing a third could unpair another one.

## [1.1.0] - 2026-12-15

### Added
- **Day and night** card on the Workshop web page: pick your nearest city (suggested from
  your phone's time zone) or paste coordinates, so the colours change at your own sunset
  and sunrise. It shows today's sunrise and sunset.
- Opening the web page sets the remote's clock from your phone if it doesn't know the
  time.

### Changed
- The location in `src/ui_config.h` is now only the default until one is saved from the
  web page.

## [1.0.0] - 2026-12-15

First release, with a ready-to-flash firmware file built by GitHub.

### Added
- Bluetooth air mouse, keyboard and media remote for a Linux home-theatre PC:
  - **Air Mouse** page: gyro pointer with an on/off button, round click doors (hold to
    drag), speed setting.
  - **D-pad** page: swipe for arrow keys, tap for Enter, Back and Menu.
  - **Macros** page: one-tap shortcuts and media keys, edited from a phone over Wi-Fi.
  - **Workshop** page: Wi-Fi setup and PIN.
- Shire theme with elven leaf-brooch art, and a hobbit door that opens at start-up and
  closes when switching off.
- Shire colours by day and dark Mirkwood colours after sunset (time from the board's
  clock chip, or briefly from home Wi-Fi).
- Customizing guide ([docs/CUSTOMIZING.md](https://github.com/Guardian0flight/shire-htpc-remote/blob/main/docs/CUSTOMIZING.md)): colours, names,
  labels, timings.
- Step-by-step build guide ([docs/BUILD.md](https://github.com/Guardian0flight/shire-htpc-remote/blob/main/docs/BUILD.md)) and a 3D-printable case
  (`case/`).
- MIT license and third-party notices.

[Unreleased]: https://github.com/Guardian0flight/shire-htpc-remote/compare/v1.3.0...HEAD
[1.3.0]: https://github.com/Guardian0flight/shire-htpc-remote/compare/v1.2.0...v1.3.0
[1.2.0]: https://github.com/Guardian0flight/shire-htpc-remote/compare/v1.1.0...v1.2.0
[1.1.0]: https://github.com/Guardian0flight/shire-htpc-remote/compare/v1.0.0...v1.1.0
[1.0.0]: https://github.com/Guardian0flight/shire-htpc-remote/releases/tag/v1.0.0
