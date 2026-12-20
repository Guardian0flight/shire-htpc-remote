// Screen layout: swipe left/right between pages. Gold dots at the bottom show the page.
#include "ui.h"
#include <esp_heap_caps.h>
#include "ui_theme.h"
#include "ui_config.h"
#include "ui_widgets.h"
#include "ui_pages.h"
#include "leaf_art.h"
#include "ble_hid.h"
#include "air_mouse.h"
#include "display.h"
#include "ui_bluetooth.h"
#include "ui_pointer.h"
#include <Arduino.h>

static const int PAGE_COUNT = 4;
static lv_obj_t *page_dots[PAGE_COUNT];
static lv_obj_t *tileview;
static lv_obj_t *pages[PAGE_COUNT];

static lv_obj_t *lbl_status;
static lv_obj_t *air_btn, *air_lbl;
static lv_obj_t *lbl_speed;
static lv_obj_t *dots;
static int s_air_state = -1;  // what the Air button shows: -1 unknown, 0 off, 1 calibrating, 2 on
static bool s_connected = false;
static int s_battery = -1;
static bool s_battery_low = false;

// =============== Mouse page ===============
// Press = button down, release = button up, so holding a door drags.
static void on_mouse_door(lv_event_t *e) {
  uint8_t button = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
  lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_PRESSED) {
    air_freeze(150);  // tapping the screen nudges the remote
    mouse_press(button);
  } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    air_freeze(150);
    mouse_release(button);
  }
}

static void make_mouse_door(lv_obj_t *parent, const char *caption, uint8_t button, lv_coord_t x) {
  lv_obj_t *door = make_round_door(parent, 80);
  lv_obj_align(door, LV_ALIGN_TOP_MID, x, 74);
  lv_obj_add_event_cb(door, on_mouse_door, LV_EVENT_ALL, (void *)(uintptr_t)button);
  lv_obj_clear_flag(door, LV_OBJ_FLAG_SCROLL_CHAIN);  // holding to drag shouldn't swipe pages

  lv_obj_t *l = make_label(parent, COLOR_TITLE);
  lv_label_set_text(l, caption);
  lv_obj_set_style_text_font(l, &lv_font_montserrat_20, 0);
  lv_obj_align_to(l, door, LV_ALIGN_OUT_BOTTOM_MID, 0, 4);
}

static void on_air(lv_event_t *e) { air_toggle(); }

static void on_speed(lv_event_t *e) {
  int delta = (int)(intptr_t)lv_event_get_user_data(e);
  AirConfig c = air_get_config();
  int s = c.speed + delta;
  if (s < 1 || s > 9) return;
  c.speed = s;
  air_set_config(c);
  ui_refresh_speed();
}

void page_mouse_build(lv_obj_t *page) {
  make_page_title(page, TITLE_MOUSE, 8);

  lbl_status = make_label(page, COLOR_TEXT);
  lv_obj_align(lbl_status, LV_ALIGN_TOP_MID, 0, 42);

  lv_obj_t *vine = lv_img_create(page);  // silver filigree divider under the status line
  lv_img_set_src(vine, filigree_src());
  lv_obj_align(vine, LV_ALIGN_TOP_MID, 0, 58);
  lv_obj_clear_flag(vine, LV_OBJ_FLAG_CLICKABLE);

  make_mouse_door(page, LABEL_LEFT_CLICK, MOUSE_LEFT, -54);
  make_mouse_door(page, LABEL_RIGHT_CLICK, MOUSE_RIGHT, 54);

  air_btn = make_oak_button(page, 176, 38, "", &air_lbl);
  lv_obj_set_style_text_font(air_lbl, &lv_font_montserrat_20, 0);
  lv_obj_align(air_btn, LV_ALIGN_TOP_MID, 0, 186);
  lv_obj_add_event_cb(air_btn, on_air, LV_EVENT_CLICKED, nullptr);

  lv_obj_t *minus = make_oak_button(page, 40, 30, LV_SYMBOL_MINUS);
  lv_obj_align(minus, LV_ALIGN_TOP_MID, -62, 230);
  lv_obj_add_event_cb(minus, on_speed, LV_EVENT_CLICKED, (void *)(intptr_t)-1);
  lv_obj_t *plus = make_oak_button(page, 40, 30, LV_SYMBOL_PLUS);
  lv_obj_align(plus, LV_ALIGN_TOP_MID, 62, 230);
  lv_obj_add_event_cb(plus, on_speed, LV_EVENT_CLICKED, (void *)(intptr_t)1);
  lbl_speed = make_label(page, COLOR_TEXT);
  lv_obj_align(lbl_speed, LV_ALIGN_TOP_MID, 0, 236);
}

// =============== Page container ===============
// Which page is showing, from the scroll position. (The tile view only records its
// "active tile" after the first page change, so asking it right after start-up gives
// nothing - that crashed the board.)
static int current_page() {
  if (!tileview) return 0;
  int idx = (lv_obj_get_scroll_x(tileview) + LV_HOR_RES / 2) / LV_HOR_RES;
  return idx < 0 ? 0 : (idx >= PAGE_COUNT ? PAGE_COUNT - 1 : idx);
}

int ui_current_page() { return current_page(); }

static void refresh_dots(int idx) {
  for (int i = 0; i < PAGE_COUNT; i++) {
    lv_obj_set_style_bg_opa(page_dots[i], i == idx ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
  }
}

static void on_page_changed(lv_event_t *e) { refresh_dots(current_page()); }

void ui_show_page(int index) {
  if (index < 0 || index >= PAGE_COUNT) return;
  lv_obj_set_tile(tileview, pages[index], LV_ANIM_OFF);
  refresh_dots(index);
}

// Wrap-around slide: the page view can't scroll past its ends, so a picture of the
// current page slides out while the page view, already on the new page, slides in.
static const uint32_t WRAP_ANIM_MS = PAGE_WRAP_SLIDE_MS;
static lv_obj_t *wrap_img;
static lv_img_dsc_t *wrap_shot;

static void wrap_anim_x(void *obj, int32_t v) { lv_obj_set_x((lv_obj_t *)obj, v); }

static void wrap_anim_done(lv_anim_t *a) {
  if (wrap_img) {
    lv_obj_del(wrap_img);
    wrap_img = nullptr;
  }
  if (wrap_shot) {
    lv_img_cache_invalidate_src(wrap_shot);
    lv_snapshot_free(wrap_shot);
    wrap_shot = nullptr;
  }
  lv_obj_set_x(tileview, 0);
}

static void slide(lv_obj_t *obj, int32_t from, int32_t to, bool finish) {
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, obj);
  lv_anim_set_values(&a, from, to);
  lv_anim_set_time(&a, WRAP_ANIM_MS);
  lv_anim_set_exec_cb(&a, wrap_anim_x);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  if (finish) lv_anim_set_ready_cb(&a, wrap_anim_done);
  lv_anim_start(&a);
}

// dir = -1: pages move left (like swiping left); +1: pages move right.
static void request_wrap(int page, int dir);

static void wrap_to(int index, int dir) {
  if (wrap_img) return;  // already sliding
  wrap_shot = lv_snapshot_take(tileview, LV_IMG_CF_TRUE_COLOR_ALPHA);
  ui_show_page(index);
  if (!wrap_shot) return;  // no memory for the picture: just jump
  wrap_img = lv_img_create(lv_scr_act());
  lv_img_set_src(wrap_img, wrap_shot);
  lv_obj_clear_flag(wrap_img, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_pos(wrap_img, 0, 0);
  lv_obj_move_to_index(wrap_img, lv_obj_get_index(tileview) + 1);  // above pages, below dots
  int w = LV_HOR_RES;
  lv_obj_set_x(tileview, -dir * w);
  slide(wrap_img, 0, dir * w, false);
  slide(tileview, -dir * w, 0, true);
}

void ui_wrap(int dir) {
  request_wrap(dir < 0 ? 0 : PAGE_COUNT - 1, dir < 0 ? -1 : 1);
}

// The wrap waits until the page view has stopped scrolling and animating, so it
// never fights LVGL's own snap-back.
static int pending_wrap_page = -1, pending_wrap_dir = 0;
static uint32_t pending_since;

static void wrap_wait_cb(lv_timer_t *t) {
  bool busy = lv_obj_is_scrolling(tileview) || lv_anim_get(tileview, nullptr) != nullptr;
  if (busy && millis() - pending_since < 600) return;
  lv_timer_del(t);
  int page = pending_wrap_page;
  pending_wrap_page = -1;
  wrap_to(page, pending_wrap_dir);
}

static void request_wrap(int page, int dir) {
  if (pending_wrap_page >= 0 || wrap_img) return;
  pending_wrap_page = page;
  pending_wrap_dir = dir;
  pending_since = millis();
  lv_timer_create(wrap_wait_cb, 15, nullptr);
}

// ---- Page swiping ----
// On its own LVGL only turns the page once the finger has dragged past the middle (or
// flicked hard). Here a quarter-screen drag, or a quick flick of an eighth, is enough,
// wherever the swipe starts (macro tiles and buttons too). Swiping outward on the first
// or last page wraps around. Controls that keep their own swipes (the D-pad pad, the
// click doors: they clear LV_OBJ_FLAG_SCROLL_CHAIN) never move the pages.
static const int SWIPE_MIN_PX = 60;
static const int FLICK_MIN_PX = 30;
static const uint32_t FLICK_MAX_MS = 250;
static int press_page = 0, turn_to = 0;

static void on_touch_down() { press_page = current_page(); }

static bool swipe_reaches_pages(lv_obj_t *pressed, lv_obj_t *scroll) {
  if (!pressed) return scroll == tileview;  // a scroll took over: was it the pages?
  for (lv_obj_t *o = pressed; o; o = lv_obj_get_parent(o)) {
    if (o == tileview) return true;
    if (!lv_obj_has_flag(o, LV_OBJ_FLAG_SCROLL_CHAIN_HOR)) return false;
  }
  return false;  // not on the pages (e.g. the Bluetooth panel)
}

static bool is_page_swipe(const TouchSwipe &s, lv_obj_t *pressed, lv_obj_t *scroll) {
  if (!tileview || wrap_img || pending_wrap_page >= 0) return false;
  int adx = abs(s.dx);
  if (adx >= 20) Serial.printf("[ui] lift: %d,%d px in %u ms (%s%s)\n", s.dx, s.dy, (unsigned)s.ms,
                               pressed ? "on a control" : "scrolled", scroll == tileview ? ", pages moving" : "");
  if (adx * 2 < abs(s.dy) * 3) return false;  // mostly up/down
  bool far = adx >= SWIPE_MIN_PX;
  bool flick = adx >= FLICK_MIN_PX && s.ms <= FLICK_MAX_MS;
  if (!far && !flick) return false;  // too small: LVGL settles back on the page
  if (!swipe_reaches_pages(pressed, scroll)) return false;
  turn_to = press_page + (s.dx < 0 ? 1 : -1);
  Serial.printf("[ui] swipe %d px in %u ms: page %d -> %d\n", s.dx, (unsigned)s.ms, press_page, turn_to);
  return true;
}

static void turn_page() {
  int to = turn_to;
  if (to >= PAGE_COUNT) {
    request_wrap(0, -1);
  } else if (to < 0) {
    request_wrap(PAGE_COUNT - 1, 1);
  } else {
    lv_obj_scroll_to_x(tileview, to * LV_HOR_RES, LV_ANIM_ON);  // replaces LVGL's own snap
  }
}

void ui_screenshot() {
  lv_img_dsc_t *shot = lv_snapshot_take(lv_scr_act(), LV_IMG_CF_TRUE_COLOR);
  if (!shot) {
    Serial.println("[shot] failed (out of memory?)");
    return;
  }
  Serial.printf("SHOT %d %d\n", shot->header.w, shot->header.h);
  const uint8_t *d = shot->data;
  static const char hex[] = "0123456789abcdef";
  char line[257];
  size_t n = shot->data_size;
  for (size_t i = 0; i < n; i += 128) {
    size_t k = 0;
    for (size_t j = i; j < i + 128 && j < n; j++) {
      line[k++] = hex[d[j] >> 4];
      line[k++] = hex[d[j] & 15];
    }
    line[k] = 0;
    Serial.println(line);
  }
  Serial.println("ENDSHOT");
  lv_snapshot_free(shot);
}

static void refresh_status() {
  if (s_battery >= 0 && s_battery_low) {
    lv_label_set_text_fmt(lbl_status, "Low battery %d%% - charge me!", s_battery);
  } else if (s_battery >= 0) {
    lv_label_set_text_fmt(lbl_status, "%s  -  %d%%", s_connected ? TEXT_CONNECTED : TEXT_WAITING,
                          s_battery);
  } else {
    lv_label_set_text(lbl_status, s_connected ? TEXT_CONNECTED : TEXT_WAITING);
  }
  set_title_lamps(s_connected);
}

void ui_build() {
  lv_obj_t *scr = lv_scr_act();
  s_air_state = -1;
  lv_obj_set_style_bg_color(scr, COLOR_BG_TOP, 0);
  lv_obj_set_style_bg_grad_color(scr, COLOR_BG_BOTTOM, 0);
  lv_obj_set_style_bg_grad_dir(scr, LV_GRAD_DIR_VER, 0);
  lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t *tv = tileview = lv_tileview_create(scr);
  lv_obj_set_size(tv, LV_HOR_RES, LV_VER_RES);
  lv_obj_set_style_bg_opa(tv, LV_OPA_TRANSP, 0);
  lv_obj_set_scrollbar_mode(tv, LV_SCROLLBAR_MODE_OFF);
  // No rubber-band stretch past the end pages: those swipes wrap around instead
  lv_obj_clear_flag(tv, LV_OBJ_FLAG_SCROLL_ELASTIC);
  lv_obj_add_event_cb(tv, on_page_changed, LV_EVENT_VALUE_CHANGED, nullptr);

  lv_obj_t *p0 = lv_tileview_add_tile(tv, 0, 0, LV_DIR_RIGHT);
  lv_obj_t *p1 = lv_tileview_add_tile(tv, 1, 0, (lv_dir_t)(LV_DIR_LEFT | LV_DIR_RIGHT));
  lv_obj_t *p2 = lv_tileview_add_tile(tv, 2, 0, (lv_dir_t)(LV_DIR_LEFT | LV_DIR_RIGHT));
  lv_obj_t *p3 = lv_tileview_add_tile(tv, 3, 0, LV_DIR_LEFT);
  pages[0] = p0;
  pages[1] = p1;
  pages[2] = p2;
  pages[3] = p3;
  for (lv_obj_t *p : pages) {
    // Pages never scroll themselves (the page view does the paging), and the art at
    // the edges must not give them scrollbars
    lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(p, LV_SCROLLBAR_MODE_OFF);
    add_corner_sprigs(p);
  }  // leaves first, so they sit behind
  display_set_swipe_hooks(on_touch_down, is_page_swipe, turn_page);

  lv_obj_set_tile(tv, p0, LV_ANIM_OFF);  // start on the Mouse page, with it recorded as active
  page_mouse_build(p0);
  page_dpad_build(p1);
  page_macros_build(p2);
  page_workshop_build(p3);

  // Page dots: green rings, filled for the current page
  dots = lv_obj_create(scr);
  lv_obj_remove_style_all(dots);
  lv_obj_set_size(dots, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(dots, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(dots, 8, 0);
  lv_obj_align(dots, LV_ALIGN_BOTTOM_MID, 0, -6);
  lv_obj_clear_flag(dots, LV_OBJ_FLAG_CLICKABLE);
  for (int i = 0; i < PAGE_COUNT; i++) {
    lv_obj_t *d = lv_obj_create(dots);
    lv_obj_set_size(d, 8, 8);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_color(d, COLOR_BUTTON, 0);
    lv_obj_set_style_border_width(d, 2, 0);
    lv_obj_set_style_bg_color(d, COLOR_BUTTON, 0);
    lv_obj_set_style_bg_opa(d, i == 0 ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(d, LV_OBJ_FLAG_CLICKABLE);
    page_dots[i] = d;
  }

  if (s_battery_low) lv_obj_set_style_text_color(lbl_status, COLOR_TEXT_WARN, 0);
  refresh_status();
  ui_set_air(air_enabled(), air_calibrated());
  ui_refresh_speed();
}

bool ui_set_palette(const UiPalette *pal) {
  if (pal == ui_pal) return true;
  // Not in the middle of a wrap-around slide (its picture and timers point into the pages)
  if (wrap_img || pending_wrap_page >= 0) return false;
  int page = current_page();
  bt_panel_close();
  ptr_panel_close();
  ui_pal = pal;
  lv_obj_del(tileview);
  lv_obj_del(dots);
  ui_widgets_reset();
  ui_build();
  ui_show_page(page);
  Serial.printf("[ui] palette: %s (free memory %u, PSRAM %u)\n", pal->name, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
  return true;
}

void ui_set_connected(bool connected) {
  if (connected == s_connected) return;
  s_connected = connected;
  refresh_status();
}

void ui_set_battery(int percent, bool low) {
  if (percent == s_battery && low == s_battery_low) return;
  s_battery = percent;
  s_battery_low = low;
  lv_obj_set_style_text_color(lbl_status, low ? COLOR_TEXT_WARN : COLOR_TEXT, 0);
  refresh_status();
}

void ui_set_air(bool on, bool calibrated) {
  int state = on ? (calibrated ? 2 : 1) : 0;
  if (state == s_air_state) return;
  s_air_state = state;
  if (state == 2) {
    lv_label_set_text(air_lbl, "Air: ON");
    lv_obj_set_style_bg_color(air_btn, COLOR_BUTTON, 0);
    lv_obj_set_style_border_color(air_btn, COLOR_ACTIVE, 0);
    lv_obj_set_style_text_color(air_lbl, COLOR_TEXT_ON_BUTTON, 0);
  } else {
    lv_label_set_text(air_lbl, state == 1 ? "Hold still..." : "Air: OFF");
    lv_obj_set_style_bg_color(air_btn, COLOR_PANEL, 0);
    lv_obj_set_style_border_color(air_btn, COLOR_BORDER, 0);
    lv_obj_set_style_text_color(air_lbl, COLOR_TEXT, 0);
  }
}

void ui_poll() {
  page_macros_poll();
  page_workshop_poll();
  bt_panel_poll();
  ptr_panel_poll();
}

void ui_refresh_speed() { lv_label_set_text_fmt(lbl_speed, "Speed %d", air_get_config().speed); }
