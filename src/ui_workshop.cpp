// Workshop page: Wi-Fi editing on/off (with where to connect + the PIN), the Bluetooth
// panel, the pointer calibration, and the light/dark theme.
#include "ui_pages.h"
#include "ui_theme.h"
#include "ui_config.h"
#include "ui_widgets.h"
#include "web_config.h"
#include "theme.h"
#include "ui_bluetooth.h"
#include "ui_pointer.h"

static lv_obj_t *wifi_btn, *wifi_lbl, *info, *pin_lbl, *forget_btn;
static uint32_t shown_version = 0;

static void on_wifi(lv_event_t *e) { web_set_enabled(!web_enabled()); }
static void on_forget(lv_event_t *e) { web_forget_wifi(); }
static void on_bluetooth(lv_event_t *e) { bt_panel_open(); }
static void on_pointer(lv_event_t *e) { ptr_panel_open(); }
static void on_theme(lv_event_t *e) { theme_set_dark(!theme_dark()); }  // redraws from loop()

static void refresh() {
  shown_version = web_version();
  bool on = web_enabled();
  lv_label_set_text(wifi_lbl, on ? "Wi-Fi: ON" : "Wi-Fi: OFF");
  lv_obj_set_style_bg_color(wifi_btn, on ? COLOR_BUTTON : COLOR_PANEL, 0);
  lv_obj_set_style_border_color(wifi_btn, on ? COLOR_ACTIVE : COLOR_BORDER, 0);
  lv_obj_set_style_text_color(wifi_lbl, on ? COLOR_TEXT_ON_BUTTON : COLOR_TEXT, 0);

  String note = web_note();
  String text;
  switch (web_mode()) {
    case WEB_OFF:
      text = web_home_ssid().length()
                 ? "Turn on to edit macros\nfrom your phone.\n\nHome Wi-Fi: " + web_home_ssid()
                 : "Turn on to edit macros\nfrom your phone.";
      break;
    case WEB_CONNECTING:
      text = "Joining " + web_home_ssid() + "...";
      break;
    case WEB_ONLINE:
      text = "On your phone open:\nairmouse.local\nor " + web_address();
      break;
    case WEB_SETUP_AP:
      text = (note.length() ? note + "\n" : String("")) + "Join Wi-Fi: " + web_ap_name() +
             "\nPassword: " + web_ap_pass() + "\nTap \"Sign in\" on your phone\nor open " + web_address();
      break;
  }
  lv_label_set_text(info, text.c_str());

  bool show_pin = web_mode() == WEB_ONLINE || web_mode() == WEB_SETUP_AP;
  if (show_pin) {
    lv_label_set_text_fmt(pin_lbl, "PIN  %s", web_pin().c_str());
    lv_obj_clear_flag(pin_lbl, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(pin_lbl, LV_OBJ_FLAG_HIDDEN);
  }

  // "Forget Wi-Fi" sits where the PIN shows, so only while Wi-Fi is off
  if (web_home_ssid().length() && web_mode() == WEB_OFF) lv_obj_clear_flag(forget_btn, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(forget_btn, LV_OBJ_FLAG_HIDDEN);

  // The text takes a varying number of lines: the PIN / forget button follow it down
  // (a smaller PIN when the setup-network text is long, to clear the buttons)
  lv_obj_update_layout(info);
  lv_coord_t room = 188 - (lv_obj_get_y(info) + lv_obj_get_height(info));
  lv_obj_set_style_text_font(pin_lbl, room >= 34 ? &lv_font_montserrat_28 : &lv_font_montserrat_20, 0);
  lv_obj_align_to(pin_lbl, info, LV_ALIGN_OUT_BOTTOM_MID, 0, 2);
  lv_obj_align_to(forget_btn, info, LV_ALIGN_OUT_BOTTOM_MID, 0, 6);
}

void page_workshop_build(lv_obj_t *page) {
  make_page_title(page, TITLE_WORKSHOP, 6);

  wifi_btn = make_oak_button(page, 176, 34, "", &wifi_lbl);
  lv_obj_set_style_text_font(wifi_lbl, &lv_font_montserrat_20, 0);
  lv_obj_align(wifi_btn, LV_ALIGN_TOP_MID, 0, 42);
  lv_obj_add_event_cb(wifi_btn, on_wifi, LV_EVENT_CLICKED, nullptr);

  info = make_label(page, COLOR_TEXT);
  lv_obj_set_width(info, 212);
  lv_label_set_long_mode(info, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(info, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(info, LV_ALIGN_TOP_MID, 0, 82);

  pin_lbl = make_label(page, COLOR_TITLE);

  forget_btn = make_oak_button(page, 170, 28, "Hold to forget Wi-Fi");
  lv_obj_add_event_cb(forget_btn, on_forget, LV_EVENT_LONG_PRESSED, nullptr);

  lv_obj_t *bt = make_oak_button(page, 100, 30, LABEL_BLUETOOTH);
  lv_obj_align(bt, LV_ALIGN_TOP_MID, -53, 190);
  lv_obj_add_event_cb(bt, on_bluetooth, LV_EVENT_CLICKED, nullptr);
  lv_obj_t *ptr = make_oak_button(page, 100, 30, LABEL_POINTER);
  lv_obj_align(ptr, LV_ALIGN_TOP_MID, 53, 190);
  lv_obj_add_event_cb(ptr, on_pointer, LV_EVENT_CLICKED, nullptr);
  lv_obj_t *th = make_oak_button(page, 120, 30, theme_dark() ? LABEL_THEME_DARK : LABEL_THEME_LIGHT);
  lv_obj_align(th, LV_ALIGN_TOP_MID, 0, 226);
  lv_obj_add_event_cb(th, on_theme, LV_EVENT_CLICKED, nullptr);

  refresh();
}

void page_workshop_poll() {
  if (info && shown_version != web_version()) refresh();
}
