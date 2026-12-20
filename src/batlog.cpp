#include "batlog.h"
#include "power.h"
#include <Arduino.h>
#include <LittleFS.h>
#include <sys/stat.h>
#include <esp_private/esp_clk.h>
#include <soc/rtc.h>

static const char *LOG_FILE = "/batlog.csv";
static const char *OLD_FILE = "/batlog.old.csv";
static const uint32_t EVERY_MS = 5 * 60 * 1000UL;
static const size_t MAX_BYTES = 48 * 1024;  // ~6 days of lines; then it moves to the old file
static bool s_ok = false;

// (exists() logs an error for a missing file; this doesn't)
static bool exists(const char *name) {
  struct stat st;
  String path = String("/littlefs") + name;
  return stat(path.c_str(), &st) == 0;
}

// Minutes on the chip's RTC clock. It keeps counting through deep rest, and starts again
// from 0 when the remote is switched on (or reset).
// (From the RTC tick count and its measured tick length, a Q19 fixed-point number of
// microseconds; the framework's own conversion overflows.)
static uint32_t clock_min() {
  uint64_t us = (rtc_time_get() * (uint64_t)esp_clk_slowclk_cal_get()) >> 19;
  return (uint32_t)(us / 60000000ULL);
}

static void write_line(const char *what) {
  if (!s_ok) return;
  File f = LittleFS.open(LOG_FILE, "a");
  if (!f) return;
  f.printf("%lu,%.3f,%d,%s\n", (unsigned long)clock_min(), battery_volts(), battery_percent(), what);
  size_t size = f.size();
  f.close();
  if (size > MAX_BYTES) {
    if (exists(OLD_FILE)) LittleFS.remove(OLD_FILE);
    LittleFS.rename(LOG_FILE, OLD_FILE);
  }
}

void batlog_begin() { s_ok = true; }  // LittleFS is mounted by macros_begin()

void batlog_event(const char *what) { write_line(what); }

void batlog_loop() {
  static uint32_t last = 0;
  uint32_t now = millis();
  if (last && now - last < EVERY_MS) return;
  if (!last && now < 10000) return;  // let the voltage reading settle after start-up
  last = now;
  write_line(power_screen_off() ? "screen off" : "screen on");
}

static void print_file(const char *name) {
  if (!exists(name)) return;
  File f = LittleFS.open(name, "r");
  if (!f) return;
  while (f.available()) {
    String line = f.readStringUntil('\n');
    Serial.printf("[batlog] %s\n", line.c_str());
  }
  f.close();
}

void batlog_print() {
  Serial.println("[batlog] minutes,volts,percent,event  (minutes since the board got power; they keep counting in deep rest)");
  print_file(OLD_FILE);
  print_file(LOG_FILE);
  Serial.println("[batlog] end");
}

void batlog_clear() {
  if (exists(OLD_FILE)) LittleFS.remove(OLD_FILE);
  if (exists(LOG_FILE)) LittleFS.remove(LOG_FILE);
  Serial.println("[batlog] cleared");
}
