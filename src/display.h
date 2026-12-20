#pragma once
#include <lvgl.h>

// Starts the LCD, backlight, touch controller and LVGL.
bool display_begin();

// Call often from loop(); runs LVGL timers and redraws.
void display_loop();

// Sends a block of RGB565 pixels straight to the panel, bypassing LVGL (animations).
void display_push(int x, int y, int w, int h, const uint16_t *pixels);

// 0-255
void display_set_brightness(uint8_t level);

// Screen off: the panel's own sleep mode, and LVGL draws nothing. Waking redraws the
// whole screen; the backlight comes on (display_set_brightness) once that's done.
void display_panel_sleep(bool sleep);
bool display_panel_asleep();

// Before drawing straight to the panel (door animations): wake it, full speed, and let
// display_set_brightness() act at once.
void display_take_over();

// Before deep sleep: the touch chip dozes and signals a touch on its INT line.
void display_touch_prepare_wake();

// Ignore a finger that's down now until it lifts (it woke the remote).
void display_swallow_touch();

// Backlight to `level` once LVGL has drawn the whole screen (start-up without the door).
void display_light_when_drawn(uint8_t level);

// True when the touch controller answered on I2C at startup.
bool touch_ok();

// Last raw touch point (for diagnostics).
bool touch_last(int16_t &x, int16_t &y);

// Page swiping (set up by the UI). At touch-down `on_press` runs. At lift-off, before
// LVGL handles it, `is_page_swipe` decides whether the touch turns the page (`pressed` is
// the touched object, or NULL if a scroll took over; `scroll` is what scrolled). If so,
// the touched object gets PRESS_LOST instead of a click, and `turn_page` runs just after
// LVGL has handled the lift.
struct TouchSwipe {
  int dx, dy;   // finger travel, pixels
  uint32_t ms;  // how long the finger was down
};
void display_set_swipe_hooks(void (*on_press)(),
                             bool (*is_page_swipe)(const TouchSwipe &s, lv_obj_t *pressed, lv_obj_t *scroll),
                             void (*turn_page)());

// Test hook: a pretend finger from (x0,y0) to (x1,y1) over `ms` milliseconds
// (same point = a tap or hold). Serial commands "tap", "hold" and "swipe".
void display_fake_touch(int x0, int y0, int x1, int y1, uint32_t ms);
