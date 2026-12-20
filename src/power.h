// Power: screen dimming/sleep, battery level, PWR button (short = screen, hold = off).
#pragma once
#include <stdint.h>

void power_begin();
void power_loop();  // call every loop()

// Something happened (touch, button): keep the screen awake.
void power_activity();

// True while the backlight is off. The first touch then only wakes the screen.
bool power_screen_off();
void power_wake();
void power_screen_sleep();

// Deep rest (see REST_AFTER_MIN): the remote sleeps deeply and restarts when woken.
// Call power_early_begin() first thing in setup(): it keeps the power on and says whether
// this start is a wake-up from deep rest (then skip the door animation and call
// power_resume()).
bool power_early_begin();
void power_resume();               // after ui_build(): back to the page and Air state of before
void power_rest_now(uint32_t wake_after_s);  // serial "rest now": also wakes on a timer (0 = no)
void power_keep_awake();           // a serial command etc.: not idle, but leave the screen alone
void power_print_rest();           // serial "rest"
void power_set_rest_after(uint32_t secs);  // serial "rest after N" (testing; until restart)

float battery_volts();  // averaged
int battery_percent();  // 0-100 from a LiPo discharge curve
bool battery_low();     // below 10 %
