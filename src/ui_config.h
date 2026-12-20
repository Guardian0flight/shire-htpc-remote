// =============================================================================
//  UI SETTINGS - names, words and timings you can change without touching code.
//  Colours live in ui_theme.h. Step-by-step guide: docs/CUSTOMIZING.md.
//  After editing, rebuild and flash:  ~/.platformio/penv/bin/pio run -t upload
// =============================================================================
#pragma once

// ---- Light and dark colours -------------------------------------------------
// The Theme button on the Workshop page switches between these, and the remote
// remembers the choice. Palettes are defined in ui_theme.cpp.
#define LIGHT_PALETTE      PALETTE_SHIRE
#define DARK_PALETTE       PALETTE_MIRKWOOD
#define START_DARK         0                    // first start-up: 0 = light, 1 = dark

// ---- Names ------------------------------------------------------------------
// The name your computer shows when it finds the remote over Bluetooth.
// Note: if you rename it after pairing, remove and re-pair it on the computer.
#define DEVICE_NAME        "Shire Air Mouse"
#define DEVICE_MAKER       "Shire Workshop"     // "manufacturer" in Bluetooth details

// ---- Start-up and shut-down animation (the hobbit door) ---------------------
#define SHOW_INTRO         1                    // 1 = play on start-up, 0 = skip it
#define SHOW_OUTRO         1                    // 1 = play when switching off, 0 = skip it
#define INTRO_CAPTION      "Shire Air Mouse"    // under the door as it opens (short: ~16 letters fit)
#define OUTRO_CAPTION      "Farewell!"          // under the door as it closes

// ---- Page titles and button labels ------------------------------------------
// Keep them short: titles ~12 letters, button labels ~6.
#define TITLE_MOUSE        "Air Mouse"
#define TITLE_DPAD         "D-pad"
#define TITLE_MACROS       "Macros"
#define TITLE_WORKSHOP     "Workshop"
#define LABEL_LEFT_CLICK   "Left"
#define LABEL_RIGHT_CLICK  "Right"
#define LABEL_DPAD_CENTRE  "OK"                 // middle of the swipe pad (also sends Enter)
#define LABEL_DPAD_BACK    "Back"               // sends Esc
#define LABEL_DPAD_MENU    "Menu"               // sends the context-menu key
#define TEXT_CONNECTED     "Connected"
#define TEXT_WAITING       "Waiting to pair"
#define TEXT_NO_MACROS     "No macros yet"
#define LABEL_THEME_LIGHT  "Theme: Light"       // Workshop page: the theme button
#define LABEL_THEME_DARK   "Theme: Dark"
#define LABEL_BLUETOOTH    "Bluetooth"          // Workshop page: opens the Bluetooth panel
#define TITLE_BLUETOOTH    "Bluetooth"          // the Bluetooth panel
#define LABEL_COMPUTER     "Computer"           // paired computers: "Computer 1", "Computer 2"...
#define LABEL_PAIR_NEW     "Pair new"
#define LABEL_DONE         "Done"
#define LABEL_POINTER      "Pointer"            // Workshop page: opens the pointer calibration
#define TITLE_POINTER      "Pointer"            // the pointer calibration screen

// ---- Screen brightness and sleep --------------------------------------------
#define SCREEN_BRIGHTNESS  200                  // 0-255 normal brightness
#define SCREEN_DIM_LEVEL   35                   // 0-255 brightness once dimmed
#define SCREEN_DIM_AFTER_S 30                   // seconds without a touch before dimming
#define SCREEN_OFF_AFTER_S 90                   // seconds without a touch before the screen turns off
// Deep rest: after this many minutes with no touch, no switch and no movement, the remote
// sleeps deeply to save the battery (a touch or any switch wakes it in a few seconds).
// 0 = never.
#define REST_AFTER_MIN     20

// ---- Feel ---------------------------------------------------------------------
#define PAGE_WRAP_SLIDE_MS 280                  // slide time when swiping past the last page
