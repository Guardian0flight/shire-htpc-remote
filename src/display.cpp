#include "display.h"
#include "board_pins.h"
#include <Arduino.h>
#include <Wire.h>
#include "i2c_bus.h"
#include "power.h"
#include <Arduino_GFX_Library.h>
#include <esp_heap_caps.h>

static Arduino_DataBus *bus = new Arduino_ESP32SPI(LCD_DC, LCD_CS, LCD_SCK, LCD_MOSI, GFX_NOT_DEFINED);
static Arduino_GFX *gfx = new Arduino_ST7789(bus, LCD_RST, 0 /*rotation*/, true /*IPS*/,
                                              LCD_WIDTH, LCD_HEIGHT,
                                              0, LCD_ROW_OFFSET, 0, LCD_ROW_OFFSET);

static const int BL_CHANNEL = 0;
static const int BUF_LINES = 40;

static lv_disp_draw_buf_t draw_buf;
static lv_disp_drv_t disp_drv;
static lv_indev_drv_t indev_drv;

static bool s_touch_ok = false;
static volatile bool s_panel_asleep = false;  // panel in its sleep mode: nothing is sent to it
static bool s_redraw_pending = false;          // woken: backlight waits until LVGL has redrawn
static uint8_t s_pending_level = 0;
static uint32_t s_redraw_since = 0;
static uint32_t s_swallow_until = 0;           // a finger seen before this (millis) only woke the remote
static bool s_pressed = false;
static int16_t s_x = 0, s_y = 0;

// ---------------- CST816T touch (minimal driver) ----------------
static bool cst816_write(uint8_t reg, uint8_t val) {
  I2CLock lock;
  Wire.beginTransmission(CST816_ADDR);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

static bool cst816_begin() {
  pinMode(TP_INT, INPUT_PULLUP);
  pinMode(TP_RST, OUTPUT);
  digitalWrite(TP_RST, LOW);
  delay(10);
  digitalWrite(TP_RST, HIGH);
  // It needs a moment after reset; once in a while (just after flashing) a bit longer
  bool found = false;
  for (int attempt = 0; attempt < 5 && !found; attempt++) {
    delay(attempt ? 100 : 60);
    I2CLock lock;
    Wire.beginTransmission(CST816_ADDR);
    found = Wire.endTransmission() == 0;
  }
  if (!found) return false;
  cst816_write(0xFE, 0x01);  // DisAutoSleep: keep answering on I2C
  return true;
}

void display_touch_prepare_wake() {
  if (!s_touch_ok) return;
  // Let the touch chip doze on its own, and pulse its INT line (20 ms) when touched:
  // that line can wake the processor from deep sleep.
  cst816_write(0xFA, 0x60);  // IrqCtl: pulse on touch and on change
  cst816_write(0xED, 200);   // IrqPluseWidth, 0.1 ms units
  cst816_write(0xFE, 0x00);  // allow auto sleep
}

// Reads finger count + first point. Returns false if no finger.
static bool cst816_read(int16_t &x, int16_t &y) {
  I2CLock lock;
  Wire.beginTransmission(CST816_ADDR);
  Wire.write(0x02);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)CST816_ADDR, (uint8_t)5) != 5) return false;
  uint8_t fingers = Wire.read();
  uint8_t xh = Wire.read(), xl = Wire.read();
  uint8_t yh = Wire.read(), yl = Wire.read();
  if (fingers == 0) return false;
  x = ((xh & 0x0F) << 8) | xl;
  y = ((yh & 0x0F) << 8) | yl;
  if (x >= LCD_WIDTH) x = LCD_WIDTH - 1;
  if (y >= LCD_HEIGHT) y = LCD_HEIGHT - 1;
  return true;
}

// ---------------- LVGL glue ----------------
void display_push(int x, int y, int w, int h, const uint16_t *pixels) {
  gfx->draw16bitRGBBitmap(x, y, (uint16_t *)pixels, w, h);
}

static void flush_cb(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_p) {
  if (s_panel_asleep) {  // nothing to show it on; the whole screen is redrawn on wake
    lv_disp_flush_ready(drv);
    return;
  }
  uint32_t w = area->x2 - area->x1 + 1;
  uint32_t h = area->y2 - area->y1 + 1;
  gfx->draw16bitRGBBitmap(area->x1, area->y1, (uint16_t *)&color_p->full, w, h);
  lv_disp_flush_ready(drv);
}

// ---- Touch reading, page swipe tracking and the pretend finger ----
// While a page slides, each frame takes ~85 ms to draw and send, and LVGL only reads the
// touch between frames: a quick flick would be seen once or not at all. So a task reads
// the touch chip every 10 ms on its own and keeps the true path of the finger; LVGL's
// read callback takes the latest point from it, and swipes are judged on the full path.
static const uint32_t TOUCH_PERIOD_MS = 10;
static const uint32_t TOUCH_PERIOD_OFF_MS = 40;
static lv_indev_t *s_indev;
static void (*s_on_press)();
static bool (*s_is_page_swipe)(const TouchSwipe &, lv_obj_t *, lv_obj_t *);
static void (*s_turn_page)();
static bool s_turn_pending;

void display_set_swipe_hooks(void (*on_press)(),
                             bool (*is_page_swipe)(const TouchSwipe &, lv_obj_t *, lv_obj_t *),
                             void (*turn_page)()) {
  s_on_press = on_press;
  s_is_page_swipe = is_page_swipe;
  s_turn_page = turn_page;
}

static struct {
  volatile bool on;
  int x0, y0, x1, y1;
  uint32_t start, ms;
} fake;

void display_fake_touch(int x0, int y0, int x1, int y1, uint32_t ms) {
  fake.on = false;
  fake.x0 = x0, fake.y0 = y0, fake.x1 = x1, fake.y1 = y1;
  fake.ms = ms < 20 ? 20 : ms;
  fake.start = millis();
  fake.on = true;
}

static bool read_finger(int16_t &x, int16_t &y) {
  if (fake.on) {
    uint32_t t = millis() - fake.start;
    if (t >= fake.ms) {
      fake.on = false;
      return false;
    }
    x = fake.x0 + (int)((int64_t)(fake.x1 - fake.x0) * t / fake.ms);
    y = fake.y0 + (int)((int64_t)(fake.y1 - fake.y0) * t / fake.ms);
    return true;
  }
  return s_touch_ok && cst816_read(x, y);
}

// Written by the touch task, read by LVGL (copies under s_touch_mux)
static portMUX_TYPE s_touch_mux = portMUX_INITIALIZER_UNLOCKED;
static struct {
  bool touched;
  int16_t x, y;                // latest point
  uint32_t downs;              // touch-downs so far
  int16_t down_x, down_y;      // where the latest touch began...
  uint32_t down_ms, last_ms;   // ...when, and when the finger was last seen
} s_finger;

static void touch_task(void *) {
  TickType_t wake = xTaskGetTickCount();
  for (;;) {
    int16_t x, y;
    bool touched = read_finger(x, y);
    uint32_t now = millis();
    portENTER_CRITICAL(&s_touch_mux);
    if (touched) {
      if (!s_finger.touched) {
        s_finger.downs++;
        s_finger.down_x = x;
        s_finger.down_y = y;
        s_finger.down_ms = now;
      }
      s_finger.x = x;
      s_finger.y = y;
      s_finger.last_ms = now;
    }
    s_finger.touched = touched;
    portEXIT_CRITICAL(&s_touch_mux);
    // Screen off: a slower look is enough to notice the touch that wakes it
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(s_panel_asleep ? TOUCH_PERIOD_OFF_MS : TOUCH_PERIOD_MS));
  }
}

static void touch_cb(lv_indev_drv_t *drv, lv_indev_data_t *data) {
  static bool waking = false;     // finger that woke the screen: ignore it until lifted
  static uint32_t seen_downs = 0;  // touch-downs LVGL has been told about
  portENTER_CRITICAL(&s_touch_mux);
  auto f = s_finger;
  portEXIT_CRITICAL(&s_touch_mux);

  // A whole tap can fit between two LVGL readings: report it pressed once anyway
  bool new_press = f.downs != seen_downs;
  bool touched = f.touched || (new_press && !s_pressed);
  if (new_press && s_pressed) touched = false;  // lifted and touched again unseen: lift first
  int16_t x = f.x, y = f.y;

  if (s_swallow_until) {  // the finger that woke the remote: ignore it until it lifts
    if (touched) waking = true;
    if (touched || (int32_t)(millis() - s_swallow_until) >= 0) s_swallow_until = 0;
  }
  if (touched && (waking || power_screen_off())) {
    if (!waking) power_wake();
    waking = true;
    seen_downs = f.downs;
    data->state = LV_INDEV_STATE_REL;
    return;
  }
  waking = false;
  if (touched && !s_pressed) {  // touch-down
    seen_downs = f.downs;
    if (s_on_press) s_on_press();
  } else if (!touched && s_pressed && s_indev && s_is_page_swipe) {  // lift-off; LVGL handles it after we return
    TouchSwipe sw = {f.x - f.down_x, f.y - f.down_y, f.last_ms - f.down_ms};
    lv_obj_t *pressed = s_indev->proc.types.pointer.act_obj;
    if (s_is_page_swipe(sw, pressed, lv_indev_get_scroll_obj(s_indev))) {
      s_turn_pending = true;
      if (pressed) {
        // The page couldn't scroll (end page), so LVGL would call this a click on
        // whatever the swipe started on. Make it a lost press instead.
        lv_event_send(pressed, LV_EVENT_PRESS_LOST, s_indev);
        lv_indev_reset(s_indev, nullptr);
      }
    }
  }
  if (touched) {
    power_activity();
    s_x = x;
    s_y = y;
    s_pressed = true;
    data->point.x = x;
    data->point.y = y;
    data->state = LV_INDEV_STATE_PR;
  } else {
    s_pressed = false;
    data->point.x = s_x;
    data->point.y = s_y;
    data->state = LV_INDEV_STATE_REL;
  }
}

void display_set_brightness(uint8_t level) {
  if (s_redraw_pending && level) {  // just woken: light up once the new picture is on
    s_pending_level = level;
    return;
  }
  ledcWrite(BL_CHANNEL, level);
}

void display_panel_sleep(bool sleep) {
  if (sleep == s_panel_asleep) return;
  if (sleep) {
    ledcWrite(BL_CHANNEL, 0);
    s_redraw_pending = false;
    s_panel_asleep = true;
    gfx->displayOff();  // sleep-in: the panel keeps its picture but stops refreshing it
  } else {
    gfx->displayOn();  // sleep-out (waits the 120 ms the panel needs)
    s_panel_asleep = false;
    // Things may have changed while it was dark (nothing was drawn): redraw everything
    // before the backlight comes on
    lv_obj_invalidate(lv_scr_act());
    lv_obj_invalidate(lv_layer_top());
    s_redraw_pending = true;
    s_pending_level = 0;
    s_redraw_since = millis();
  }
}

bool display_panel_asleep() { return s_panel_asleep; }

void display_take_over() {
  if (s_panel_asleep) {
    gfx->displayOn();
    s_panel_asleep = false;
    lv_obj_invalidate(lv_scr_act());  // for when LVGL gets the screen back
  }
  s_redraw_pending = false;  // the caller sets the backlight itself
  if (getCpuFrequencyMhz() < 240) setCpuFrequencyMhz(240);
}

void display_swallow_touch() { s_swallow_until = millis() + 1500; }

void display_light_when_drawn(uint8_t level) {
  ledcWrite(BL_CHANNEL, 0);
  lv_obj_invalidate(lv_scr_act());
  s_redraw_pending = true;
  s_pending_level = level;
  s_redraw_since = millis();
}

bool display_begin() {
  ledcSetup(BL_CHANNEL, 5000, 8);
  ledcAttachPin(LCD_BL, BL_CHANNEL);
  display_set_brightness(0);

  if (!gfx->begin(40000000)) {
    Serial.println("[display] gfx->begin failed");
    return false;
  }
  gfx->fillScreen(BLACK);
  display_set_brightness(200);

  s_touch_ok = cst816_begin();
  Serial.printf("[touch] CST816 %s\n", s_touch_ok ? "found" : "NOT found");
  xTaskCreatePinnedToCore(touch_task, "touch", 3072, nullptr, 4, nullptr, 0);

  lv_init();
  size_t buf_px = LCD_WIDTH * BUF_LINES;
  lv_color_t *buf1 = (lv_color_t *)heap_caps_malloc(buf_px * sizeof(lv_color_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  lv_color_t *buf2 = (lv_color_t *)heap_caps_malloc(buf_px * sizeof(lv_color_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  if (!buf1 || !buf2) {
    Serial.println("[display] LVGL buffer alloc failed");
    return false;
  }
  lv_disp_draw_buf_init(&draw_buf, buf1, buf2, buf_px);

  lv_disp_drv_init(&disp_drv);
  disp_drv.hor_res = LCD_WIDTH;
  disp_drv.ver_res = LCD_HEIGHT;
  disp_drv.flush_cb = flush_cb;
  disp_drv.draw_buf = &draw_buf;
  lv_disp_drv_register(&disp_drv);

  lv_indev_drv_init(&indev_drv);
  indev_drv.type = LV_INDEV_TYPE_POINTER;
  indev_drv.read_cb = touch_cb;
  // Read the touch every 10 ms (LVGL's default is 30) so quick flicks are seen. Momentum
  // fades per reading, so fade it slower to scroll as far as before.
  indev_drv.scroll_throw = 4;
  s_indev = lv_indev_drv_register(&indev_drv);
  lv_timer_set_period(s_indev->driver->read_timer, 10);
  return true;
}

void display_loop() {
  lv_timer_handler();
  if (s_redraw_pending) {
    lv_disp_t *disp = lv_disp_get_default();
    if ((disp && disp->inv_p == 0) || millis() - s_redraw_since > 500) {
      s_redraw_pending = false;
      if (s_pending_level) ledcWrite(BL_CHANNEL, s_pending_level);
    }
  }
  if (s_turn_pending) {  // LVGL has now handled the lift-off (and started its own snap)
    s_turn_pending = false;
    if (s_turn_page) s_turn_page();
  }
}

bool touch_ok() { return s_touch_ok; }

bool touch_last(int16_t &x, int16_t &y) {
  x = s_x;
  y = s_y;
  return s_pressed;
}
