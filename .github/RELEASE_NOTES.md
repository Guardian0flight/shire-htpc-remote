Ready-to-flash firmware for the **Shire Air Mouse**, built by GitHub Actions from the source
code at this release's tag.

### Download
- **`shire-air-mouse-<version>.bin`**: the one-file firmware image (flash it at address **0x0**).
- `SHA256SUMS.txt`: checksum, to confirm your download is complete and unchanged.
- `LICENSE`, `THIRD_PARTY_NOTICES.md`: licenses of this project and the libraries inside it.

### Flash it from your browser (no install)
Plug the board in with a USB-C data cable, open
**[Espressif's web flasher](https://espressif.github.io/esptool-js/)** in **Chrome or Edge**,
click **Connect**, choose the board's port, set **Flash Address** to `0x0`, pick the `.bin`
file and click **Program**. Then press the board's **RST** button.
Step-by-step instructions and a command-line alternative:
[docs/BUILD.md](https://github.com/Guardian0flight/shire-htpc-remote/blob/main/docs/BUILD.md#5b-or-flash-a-ready-made-firmware-file).

### Before you flash
- **Board**: Waveshare ESP32-S3-Touch-LCD-1.69 with 8 MB PSRAM (current boards). Early
  boards without PSRAM use different power pins: build from source with `BOARD_REV_OLD 1`.
- Flashing this image **resets saved settings**: air-mouse speed, pointer calibration,
  theme, saved Wi-Fi and Bluetooth pairings. Remove the old "Shire Air Mouse" from your
  computer's Bluetooth list and pair again, and run **Workshop → Pointer** (it offers itself
  the first time you switch Air on). Your macros are kept.

### Licenses
The project is MIT-licensed. The firmware includes open-source libraries under their own
licenses (MIT, BSD, Apache-2.0, LGPL-2.1, SIL OFL); see `THIRD_PARTY_NOTICES.md`. The
complete source for this build is the tagged source code attached below.

A fan-made project, not affiliated with the Tolkien Estate or Middle-earth Enterprises.
