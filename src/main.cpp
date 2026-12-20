// Shire Air Mouse: start-up, the main loop and the serial commands.
#include <Arduino.h>
#include <Wire.h>
#include "board_pins.h"
#include "i2c_bus.h"
#include "display.h"
#include "imu.h"
#include "ble_hid.h"
#include "air_mouse.h"
#include "buttons.h"
#include "macros.h"
#include "web_config.h"
#include "power.h"
#include "hobbit_door.h"
#include "ui.h"
#include "ui_config.h"
#include "theme.h"
#include "ui_bluetooth.h"
#include "ui_pointer.h"
#include "batlog.h"

// Firmware version: release builds set it from the Git tag (-DFW_VERSION=\"v1.0.0\").
#ifndef FW_VERSION
#define FW_VERSION "dev"
#endif

static bool imu_ok = false;

static void update_status() {
  bool conn = ble_hid_connected();
  ui_set_connected(conn);
  ui_poll();
  ui_set_air(air_enabled(), air_calibrated());

  static uint32_t last_bat = 0;
  if (last_bat == 0 || millis() - last_bat > 5000) {
    last_bat = millis();
    int p = battery_percent();
    ui_set_battery(p, battery_low());
    ble_hid_set_battery(p);
  }

  static uint32_t last_log = 0;
  if (millis() - last_log > 5000) {
    last_log = millis();
    Serial.printf("[status] ble=%s touch=%s imu=%s air=%s calibrated=%s bat=%.2fV (%d%%) screen=%s\n",
                  conn ? "connected" : "advertising", touch_ok() ? "ok" : "MISSING",
                  imu_ok ? "ok" : "MISSING", air_enabled() ? "on" : "off",
                  air_calibrated() ? "yes" : "no", battery_volts(), battery_percent(),
                  power_screen_off() ? "off" : "on");
  }
}

// Serial commands, e.g. "speed 6", "swap", "invx", "invy", "air", "cfg", "btn",
// "macros", "run 3", "macros reset".
static void poll_serial() {
  static String line;
  while (Serial.available()) {
    char c = Serial.read();
    if (c != '\n' && c != '\r') {
      if (line.length() < 40) line += c;
      continue;
    }
    line.trim();
    if (line.length() == 0) continue;
    AirConfig cfg = air_get_config();
    if (line.startsWith("speed ")) {
      cfg.speed = line.substring(6).toInt();
      air_set_config(cfg);
      ui_refresh_speed();
    } else if (line == "swap") {
      air_swap_axis();
    } else if (line == "invx") {
      cfg.invert_x = !cfg.invert_x;
      air_set_config(cfg);
    } else if (line == "invy") {
      cfg.invert_y = !cfg.invert_y;
      air_set_config(cfg);
    } else if (line == "air") {
      air_toggle();
    } else if (line == "macros") {
      Serial.println(macros_to_json());
    } else if (line == "macros reset") {
      macros_reset_defaults();
      Serial.println("[macros] reset to defaults");
    } else if (line.startsWith("run ")) {
      int n = line.substring(4).toInt();
      if (n >= 1 && n <= macros_count()) macro_run(n - 1);
      else Serial.println("[macros] no such macro");
    } else if (line == "wifi on" || line == "wifi off") {
      web_set_enabled(line == "wifi on");
    } else if (line == "shot") {
      ui_screenshot();
    } else if (line.startsWith("page ")) {
      ui_show_page(line.substring(5).toInt());
    } else if (line == "where") {
      Serial.printf("[ui] page %d%s\n", ui_current_page(), bt_panel_is_open() ? ", Bluetooth panel open" : "");
    } else if (line == "version") {
      Serial.printf("[main] %s firmware %s\n", DEVICE_NAME, FW_VERSION);
    } else if (line == "theme light" || line == "theme dark") {
      theme_set_dark(line == "theme dark");
    } else if (line.startsWith("tap ") || line.startsWith("hold ") || line.startsWith("swipe ")) {
      // Pretend finger: "tap x y", "hold x y ms", "swipe x0 y0 x1 y1 ms"
      int a[5] = {0, 0, 0, 0, 0};
      int n = sscanf(line.c_str() + line.indexOf(' ') + 1, "%d %d %d %d %d", &a[0], &a[1], &a[2], &a[3], &a[4]);
      if (line[0] == 't' && n >= 2) display_fake_touch(a[0], a[1], a[0], a[1], 60);
      else if (line[0] == 'h' && n >= 3) display_fake_touch(a[0], a[1], a[0], a[1], a[2]);
      else if (line[0] == 's' && n >= 5) display_fake_touch(a[0], a[1], a[2], a[3], a[4]);
    } else if (line == "bt renumber") {
      bt_renumber();
      bt_print();
    } else if (line == "bt") {
      BtComputer pcs[8];
      int n = bt_list(pcs, 8);
      Serial.printf("[bt] %d paired, selected %d, in use %d, pairing %d s\n", n, bt_selected(), bt_active(), bt_pair_seconds_left());
      for (int i = 0; i < n; i++)
        Serial.printf("[bt]   Computer %d%s%s%s\n", pcs[i].number, pcs[i].selected ? " selected" : "",
                      pcs[i].active ? " in-use" : "", pcs[i].connected && !pcs[i].active ? " connected(on hold)" : "");
      bt_print();
    } else if (line == "intro") {
      door_intro_play();
    } else if (line == "outro") {
      door_outro_play();
      display_set_brightness(SCREEN_BRIGHTNESS);
    } else if (line.startsWith("doorf ")) {  // doorf i|o <ms>: show one animation frame
      door_debug_frame(line.charAt(6) == 'o', line.substring(8).toInt());
    } else if (line == "doorclear") {
      door_debug_clear();
    } else if (line == "wrapl") {
      ui_wrap(-1);
    } else if (line == "wrapr") {
      ui_wrap(1);
    } else if (line == "btn") {
      buttons_print_state();
    } else if (line == "cfg") {
      air_print_config();
    } else if (line == "calibrate") {
      ptr_panel_open();
    } else if (line.startsWith("gyro ")) {  // test hook: "gyro x y z ms" pretend rotation
      float x = 0, y = 0, z = 0;
      int ms = 0;
      if (sscanf(line.c_str() + 5, "%f %f %f %d", &x, &y, &z, &ms) == 4) air_fake_rotation(x, y, z, ms);
    } else if (line == "calibrate reset") {
      air_forget_pointer();
    } else if (line == "screen off") {
      power_screen_sleep();
    } else if (line == "rest") {
      power_print_rest();
    } else if (line.startsWith("rest after ")) {  // testing: deep rest after N s idle, until restart
      power_set_rest_after(line.substring(11).toInt());
      power_print_rest();
    } else if (line.startsWith("rest now")) {  // "rest now [s]": deep rest, timer wake after s (default 15)
      int secs = line.length() > 9 ? line.substring(9).toInt() : 15;
      power_rest_now(secs < 0 ? 0 : secs);
    } else if (line == "batlog") {
      batlog_print();
    } else if (line == "batlog clear") {
      batlog_clear();
    } else {
      Serial.println("commands: speed <1-9> | swap | invx | invy | calibrate [reset] | gyro x y z ms | air | cfg | btn | macros | run <n> | macros reset | wifi on|off | page <0-3> | shot | theme light|dark | bt | screen off | rest | rest after <s> | rest now [s] | batlog [clear] | tap x y | hold x y ms | swipe x0 y0 x1 y1 ms");
    }
    power_keep_awake();
    line = "";
  }
}

void setup() {
  // Keep the board powered when running from battery (and see if it woke from deep rest)
  bool woke = power_early_begin();
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  Serial.begin(115200);
  delay(300);
  Serial.printf("\n=== %s firmware %s ===\n", DEVICE_NAME, FW_VERSION);

  i2c_mutex();  // create the bus lock before any task uses I2C
  Wire.begin(I2C_SDA, I2C_SCL, 400000);
  analogReadResolution(12);

  if (!display_begin()) Serial.println("[main] display init failed");
  power_begin();
  display_set_brightness(0);  // the door animation fades the screen up
  imu_ok = imu_begin();
  ble_hid_begin(DEVICE_NAME);
  if (imu_ok) air_begin();
  macros_begin();
  batlog_begin();
  if (!woke) batlog_event("switched on");
  web_begin();
  theme_begin();  // picks the light or dark palette before the screen is built
  ui_build();
  buttons_begin();
  if (woke) {
    power_resume();  // back to where it was; light up once the screen is drawn
    display_light_when_drawn(SCREEN_BRIGHTNESS);
  } else {
    door_intro_play();
  }
  power_activity();
}

void loop() {
  static uint32_t last = 0;
  if (millis() - last > 100) {
    last = millis();
    update_status();
  }
  buttons_poll();
  poll_serial();
  web_loop();
  theme_loop();
  ble_hid_loop();
  power_loop();
  batlog_loop();
  display_loop();
  delay(power_screen_off() ? 20 : 5);  // screen off: wake less often
}
