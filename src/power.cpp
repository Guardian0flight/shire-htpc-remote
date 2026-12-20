#include "power.h"
#include "hobbit_door.h"
#include "board_pins.h"
#include "display.h"
#include <Arduino.h>
#include <lvgl.h>
#include <driver/rtc_io.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include "ui_theme.h"
#include "ui_config.h"
#include "ui.h"
#include "air_mouse.h"
#include "imu.h"
#include "ble_hid.h"
#include "web_config.h"
#include "batlog.h"

// ---- Tuning ----
// Brightness and sleep timings: see ui_config.h
static const uint8_t BRIGHT = SCREEN_BRIGHTNESS;
static const uint8_t DIM = SCREEN_DIM_LEVEL;
static const uint32_t DIM_AFTER_MS = SCREEN_DIM_AFTER_S * 1000UL;
static const uint32_t OFF_AFTER_MS = SCREEN_OFF_AFTER_S * 1000UL;
static const uint32_t PWR_HOLD_MS = 2000;   // hold PWR this long to switch off
// The PWR button's resting level is learned after start-up (it may still be held
// from switching on), so a wrong guess can never make the remote switch itself off.
static int s_pwr_idle = -1;
static inline bool pwr_pressed(int level) { return s_pwr_idle >= 0 && level != s_pwr_idle; }

static uint32_t s_rest_after_ms = REST_AFTER_MIN * 60000UL;  // serial "rest after N" shortens it for testing
static const uint32_t CPU_MHZ_ON = 240;   // screen on: smooth page slides
static const uint32_t CPU_MHZ_OFF = 80;   // screen off: plenty for pointing and Bluetooth

enum ScreenState { SCREEN_ON, SCREEN_DIM, SCREEN_OFF };
static ScreenState s_state = SCREEN_ON;
static volatile uint32_t s_last_activity = 0;
static uint32_t s_last_busy = 0;  // serial commands etc.: not idle, screen left alone

// Kept in RTC memory through deep rest (lost when the power is cut)
static const uint32_t REST_MAGIC = 0x5E5717A1;
RTC_DATA_ATTR static struct {
  uint32_t magic;  // REST_MAGIC: the remote went into deep rest (not switched off)
  int8_t page;
  bool air;
} s_rest;
static bool s_woke = false;
static const char *s_wake_reason = "";
static float s_volts = 0;

// ---------------- Battery ----------------
static float read_volts_once() {
  uint32_t sum = 0;
  for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(BAT_ADC);
  return sum / 16.0f * BAT_DIVIDER / 1000.0f;
}

float battery_volts() { return s_volts; }

int battery_percent() {
  // Typical single-cell LiPo resting voltage -> charge
  static const float V[] = {3.30f, 3.40f, 3.50f, 3.60f, 3.65f, 3.70f, 3.75f, 3.80f, 3.90f, 4.00f, 4.10f, 4.18f};
  static const int P[] = {0, 3, 7, 15, 22, 32, 42, 52, 65, 78, 90, 100};
  const int n = sizeof(V) / sizeof(V[0]);
  float v = s_volts;
  if (v <= V[0]) return 0;
  if (v >= V[n - 1]) return 100;
  for (int i = 1; i < n; i++) {
    if (v < V[i]) {
      float t = (v - V[i - 1]) / (V[i] - V[i - 1]);
      return P[i - 1] + (int)(t * (P[i] - P[i - 1]) + 0.5f);
    }
  }
  return 100;
}

bool battery_low() { return battery_percent() < 10; }

// ---------------- Screen ----------------
static void set_state(ScreenState st) {
  if (st == s_state) return;
  ScreenState was = s_state;
  s_state = st;
  if (st == SCREEN_OFF) {
    display_panel_sleep(true);
    setCpuFrequencyMhz(CPU_MHZ_OFF);
    Serial.println("[pwr] screen off: resting");
  } else if (was == SCREEN_OFF) {
    setCpuFrequencyMhz(CPU_MHZ_ON);
    display_panel_sleep(false);
  }
  display_set_brightness(st == SCREEN_ON ? BRIGHT : st == SCREEN_DIM ? DIM : 0);
}

void power_activity() {
  s_last_activity = millis();
  if (s_state != SCREEN_ON) set_state(SCREEN_ON);
}

bool power_screen_off() { return s_state == SCREEN_OFF; }
void power_wake() { power_activity(); }
void power_screen_sleep() { set_state(SCREEN_OFF); }

// ---------------- Switching off ----------------
static lv_obj_t *s_prompt = nullptr;

static void show_off_prompt() {
  set_state(SCREEN_ON);
  if (s_prompt) return;
  s_prompt = lv_obj_create(lv_layer_top());
  lv_obj_set_size(s_prompt, LV_HOR_RES, LV_VER_RES);
  lv_obj_set_style_bg_color(s_prompt, COLOR_PROMPT_BG, 0);
  lv_obj_set_style_border_width(s_prompt, 0, 0);
  lv_obj_t *l = lv_label_create(s_prompt);
  lv_label_set_text(l, "Farewell!\n\nRelease to\nswitch off");
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_color(l, COLOR_TITLE, 0);
  lv_obj_set_style_text_font(l, &lv_font_montserrat_20, 0);
  lv_obj_center(l);
}

static void hide_off_prompt() {
  if (s_prompt) lv_obj_del(s_prompt);
  s_prompt = nullptr;
}

static void switch_off() {
  Serial.println("[pwr] switching off");
  hide_off_prompt();
  door_outro_play();  // back out through the hobbit door; ends with the backlight off
  // On battery: releasing SYS_EN cuts the power right away.
  digitalWrite(SYS_EN, LOW);
  delay(500);
  // Still running, so we're on USB power: deep sleep until a switch is pressed.
  Serial.println("[pwr] on USB power: deep sleep (press a switch or BOOT to wake)");
  Serial.flush();
  const gpio_num_t wake_pins[] = {(gpio_num_t)BTN_LEFT, (gpio_num_t)BTN_RIGHT, (gpio_num_t)BTN_AIR,
                                  (gpio_num_t)BOOT_BTN};
  uint64_t mask = 0;
  for (gpio_num_t p : wake_pins) {
    rtc_gpio_pullup_en(p);
    rtc_gpio_pulldown_dis(p);
    mask |= 1ULL << p;
  }
  esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
  esp_sleep_enable_ext1_wakeup(mask, ESP_EXT1_WAKEUP_ANY_LOW);
  esp_deep_sleep_start();
}

// ---------------- Deep rest ----------------
// The remote stays switched on (SYS_EN held high) but the processor sleeps; a switch, the
// BOOT button or a touch (the touch chip's INT line) wakes it, and it starts up again
// without the door animation, back on the page and Air state it had.
static const gpio_num_t WAKE_SWITCHES[] = {(gpio_num_t)BTN_LEFT, (gpio_num_t)BTN_RIGHT, (gpio_num_t)BTN_AIR,
                                           (gpio_num_t)BOOT_BTN};

static void deep_rest(uint32_t wake_after_s) {
  for (gpio_num_t p : WAKE_SWITCHES) {
    if (digitalRead(p) == LOW) {  // held down: it would wake straight away
      Serial.printf("[pwr] not resting: GPIO%d is pressed\n", p);
      s_last_busy = millis();
      return;
    }
  }
  Serial.printf("[pwr] deep rest%s\n", wake_after_s ? " (timer wake for testing)" : "");
  batlog_event("rest");
  s_rest.magic = REST_MAGIC;
  s_rest.page = ui_current_page();
  s_rest.air = air_enabled();
  air_save_for_rest();
  ble_hid_prepare_sleep();  // say goodbye to the computer rather than vanish
  display_set_brightness(0);
  display_panel_sleep(true);
  display_touch_prepare_wake();
  imu_sleep();
  delay(150);
  bool touch_wake = touch_ok() && digitalRead(TP_INT) == HIGH;

  // Keep the power on and the backlight off while asleep
  ledcDetachPin(LCD_BL);
  pinMode(LCD_BL, OUTPUT);
  digitalWrite(LCD_BL, LOW);
  gpio_hold_en((gpio_num_t)LCD_BL);
  gpio_hold_en((gpio_num_t)SYS_EN);
  gpio_deep_sleep_hold_en();

  uint64_t mask = 0;
  for (gpio_num_t p : WAKE_SWITCHES) {
    rtc_gpio_pullup_en(p);
    rtc_gpio_pulldown_dis(p);
    mask |= 1ULL << p;
  }
  if (touch_wake) {
    rtc_gpio_pullup_en((gpio_num_t)TP_INT);
    rtc_gpio_pulldown_dis((gpio_num_t)TP_INT);
    mask |= 1ULL << TP_INT;
  } else {
    Serial.println("[pwr] touch can't wake it this time (INT line busy): use a switch");
  }
  esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
  esp_sleep_enable_ext1_wakeup(mask, ESP_EXT1_WAKEUP_ANY_LOW);
  if (wake_after_s) esp_sleep_enable_timer_wakeup((uint64_t)wake_after_s * 1000000ULL);
  Serial.flush();
  esp_deep_sleep_start();
}

void power_rest_now(uint32_t wake_after_s) { deep_rest(wake_after_s); }

void power_keep_awake() { s_last_busy = millis(); }

static uint32_t s_test_wake_s = 0;  // set by "rest after": wake on a timer too, for testing
void power_set_rest_after(uint32_t secs) {
  s_rest_after_ms = secs * 1000UL;
  s_test_wake_s = 15;
}

// Why it isn't resting yet ("" = it may rest now)
static const char *rest_blocker(uint32_t now) {
  if (!s_rest_after_ms) return "deep rest is off (REST_AFTER_MIN 0)";
  if (s_state != SCREEN_OFF) return "screen on";
  if (now - s_last_activity < s_rest_after_ms) return "touched or clicked recently";
  if (now - s_last_busy < s_rest_after_ms) return "serial command recently";
  if (now - air_last_motion_ms() < s_rest_after_ms) return "moved recently";
  if (web_enabled()) return "Wi-Fi is on";
  if (bt_pair_seconds_left()) return "pairing mode";
  return "";
}

void power_print_rest() {
  uint32_t now = millis();
  uint32_t last = s_last_activity;
  if ((int32_t)(s_last_busy - last) > 0) last = s_last_busy;
  if ((int32_t)(air_last_motion_ms() - last) > 0) last = air_last_motion_ms();
  const char *why = rest_blocker(now);
  uint32_t idle_s = (now - last) / 1000;
  Serial.printf("[pwr] deep rest after %lu s idle; idle for %lu s; %s. Screen %s, panel %s, CPU %lu MHz\n",
                (unsigned long)(s_rest_after_ms / 1000), (unsigned long)idle_s, *why ? why : "due now",
                s_state == SCREEN_ON ? "on" : s_state == SCREEN_DIM ? "dim" : "off",
                display_panel_asleep() ? "asleep" : "awake", (unsigned long)getCpuFrequencyMhz());
}

bool power_early_begin() {
  // On battery the board only stays powered while SYS_EN is high
  pinMode(SYS_EN, OUTPUT);
  digitalWrite(SYS_EN, HIGH);
  gpio_hold_dis((gpio_num_t)SYS_EN);  // held high through deep rest
  gpio_hold_dis((gpio_num_t)LCD_BL);
  gpio_deep_sleep_hold_dis();
  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  s_woke = s_rest.magic == REST_MAGIC && (cause == ESP_SLEEP_WAKEUP_EXT1 || cause == ESP_SLEEP_WAKEUP_TIMER);
  if (s_woke) {
    uint64_t pins = cause == ESP_SLEEP_WAKEUP_EXT1 ? esp_sleep_get_ext1_wakeup_status() : 0;
    s_wake_reason = cause == ESP_SLEEP_WAKEUP_TIMER ? "timer"
                    : (pins & (1ULL << TP_INT))  ? "touch"
                                                 : "switch";
  }
  s_rest.magic = 0;
  return s_woke;
}

void power_resume() {
  if (!s_woke) return;
  Serial.printf("[pwr] woke from deep rest (%s): page %d, Air %s\n", s_wake_reason, s_rest.page,
                s_rest.air ? "on" : "off");
  char what[24];
  snprintf(what, sizeof(what), "wake (%s)", s_wake_reason);
  batlog_event(what);
  if (s_rest.page >= 0) ui_show_page(s_rest.page);
  if (s_rest.air) air_set_enabled(true);
  if (!strcmp(s_wake_reason, "touch")) display_swallow_touch();  // that finger only wakes it
}

// ---------------- Main ----------------
void power_begin() {
  pinMode(SYS_OUT, INPUT_PULLUP);
  s_volts = read_volts_once();
  s_last_activity = millis();
  display_set_brightness(BRIGHT);
  Serial.printf("[pwr] battery %.2f V (%d%%), PWR button reads %d\n", s_volts, battery_percent(),
                digitalRead(SYS_OUT));
}

void power_loop() {
  uint32_t now = millis();

  // Battery: smooth reading every 2 s
  static uint32_t last_bat = 0;
  if (now - last_bat > 2000) {
    last_bat = now;
    s_volts = s_volts * 0.8f + read_volts_once() * 0.2f;
  }

  // Screen timeouts
  uint32_t idle = now - s_last_activity;
  if (idle > OFF_AFTER_MS) set_state(SCREEN_OFF);
  else if (idle > DIM_AFTER_MS && s_state == SCREEN_ON) set_state(SCREEN_DIM);

  // Deep rest
  static uint32_t last_rest_check = 0;
  if (now - last_rest_check > 1000) {
    last_rest_check = now;
    if (!*rest_blocker(now)) deep_rest(s_test_wake_s);
  }

  // PWR button: short press = screen on/off; hold 2 s then release = switch off
  static int last_level = -1;
  static uint32_t level_since = 0, pressed_at = 0;
  static bool tracking = false;  // a press that started after we learned the resting level
  int level = digitalRead(SYS_OUT);
  if (level != last_level) {
    if (last_level != -1) Serial.printf("[pwr] PWR button pin = %d\n", level);
    last_level = level;
    level_since = now;
    if (pwr_pressed(level)) {
      pressed_at = now;
      tracking = true;
    } else if (tracking) {
      tracking = false;
      uint32_t held = now - pressed_at;
      if (held >= PWR_HOLD_MS) {
        switch_off();
      } else if (held > 40) {
        if (s_state == SCREEN_OFF) power_activity();
        else set_state(SCREEN_OFF);
      }
    }
  }
  if (tracking) {
    uint32_t held = now - pressed_at;
    if (held > 8000) {
      // "Pressed" for far too long: the resting level was learned wrong. Re-learn it.
      tracking = false;
      s_pwr_idle = level;
      hide_off_prompt();
      Serial.printf("[pwr] re-learned PWR resting level = %d\n", level);
    } else if (held >= PWR_HOLD_MS) {
      show_off_prompt();
    }
  }
  // Learn the resting level: whatever the pin settles on (stable 1.5 s) after start-up
  if (s_pwr_idle < 0 && now > 3000 && now - level_since > 1500) {
    s_pwr_idle = level;
    Serial.printf("[pwr] PWR button rests at %d; pressed = %d\n", level, !level);
  }
}
