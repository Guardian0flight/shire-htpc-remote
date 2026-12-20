// Pointer calibration screen. Like the Bluetooth panel, it only changes its own widgets
// from ptr_panel_poll(), never inside a widget's event.
#include "ui_pointer.h"
#include <Arduino.h>
#include "ui_theme.h"
#include "ui_config.h"
#include "ui_widgets.h"
#include "leaf_art.h"
#include "air_mouse.h"

static lv_obj_t *panel, *step_lbl, *symbol, *instr, *hint, *bar;
static lv_obj_t *btn_left, *btn_left_lbl, *btn_right, *btn_right_lbl;
static int shown_step = -1, shown_problem = -1, shown_progress = -1;
static bool close_requested, restart_requested;
RTC_DATA_ATTR static bool prompted;  // offered once per switch-on (kept through deep rest)

struct StepText {
  const char *symbol, *instr, *hint;
};
static const StepText STEPS[] = {
    {"", "", ""},
    {LV_SYMBOL_PAUSE, "Point at the screen\nand hold still", "Hold it the way you\nnormally point."},
    {LV_SYMBOL_UP, "Tilt the tip up", "As if pointing at\nthe ceiling."},
    {LV_SYMBOL_DOWN, "Now tilt it down", "Toward the floor."},
    {LV_SYMBOL_LEFT, "Turn it to the left", "Swing the tip left,\nkeeping it level."},
    {LV_SYMBOL_OK, "All set!", "Switch Air on and\npoint around."},
    {LV_SYMBOL_WARNING, "Calibration stopped", "Nothing moved for a while.\nYour old settings are kept."},
};

static const char *problem_hint(AirCalStep step, AirCalProblem p) {
  switch (p) {
    case CAL_MOVED: return "Keep it still for\na moment.";
    case CAL_TURNED: return step == CAL_UP ? "That was a turn.\nTilt the tip up instead." : "That was a turn.\nTilt the tip down instead.";
    case CAL_TILTED: return "That was a tilt.\nSwing the tip left, level.";
    case CAL_SAME_WAY: return "That went up again.\nTilt the tip down.";
    case CAL_TOO_QUICK: return "Hold it there for\na moment, then go on.";
    default: return nullptr;
  }
}

static void on_left(lv_event_t *e) {  // Cancel / Try again
  if (shown_step == CAL_FAILED) restart_requested = true;
  else close_requested = true;
}
static void on_right(lv_event_t *e) { close_requested = true; }  // Done / Close

static void refresh(const AirCalStatus &st) {
  int progress = (int)(st.progress * 100);
  if (st.step != shown_step || st.problem != shown_problem) {
    const StepText &t = STEPS[st.step];
    lv_label_set_text(symbol, t.symbol);
    lv_label_set_text(instr, t.instr);
    const char *ph = st.step < CAL_DONE ? problem_hint(st.step, st.problem) : nullptr;
    lv_label_set_text(hint, ph ? ph : t.hint);
    lv_obj_set_style_text_color(hint, ph ? COLOR_TEXT_WARN : COLOR_TEXT_SOFT, 0);
    if (st.step >= CAL_STILL && st.step <= CAL_LEFT) lv_label_set_text_fmt(step_lbl, "Step %d of 4", st.step - CAL_STILL + 1);
    else lv_label_set_text(step_lbl, "");

    bool running = st.step < CAL_DONE;
    if (running) lv_obj_clear_flag(bar, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(bar, LV_OBJ_FLAG_HIDDEN);
    // Running: Cancel. Done: Done. Failed: Try again + Close.
    if (st.step == CAL_FAILED) {
      lv_label_set_text(btn_left_lbl, "Try again");
      lv_obj_align(btn_left, LV_ALIGN_TOP_MID, -50, 222);
      lv_obj_clear_flag(btn_left, LV_OBJ_FLAG_HIDDEN);
      lv_obj_clear_flag(btn_right, LV_OBJ_FLAG_HIDDEN);
    } else if (st.step == CAL_DONE) {
      lv_obj_add_flag(btn_left, LV_OBJ_FLAG_HIDDEN);
      lv_obj_align(btn_right, LV_ALIGN_TOP_MID, 0, 222);
      lv_obj_clear_flag(btn_right, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_label_set_text(btn_left_lbl, "Cancel");
      lv_obj_align(btn_left, LV_ALIGN_TOP_MID, 0, 222);
      lv_obj_clear_flag(btn_left, LV_OBJ_FLAG_HIDDEN);
      lv_obj_add_flag(btn_right, LV_OBJ_FLAG_HIDDEN);
    }
    if (st.step == CAL_FAILED) lv_obj_align(btn_right, LV_ALIGN_TOP_MID, 56, 222);
    lv_label_set_text(btn_right_lbl, st.step == CAL_FAILED ? "Close" : LABEL_DONE);
    shown_step = st.step;
    shown_problem = st.problem;
    shown_progress = -1;
  }
  if (progress != shown_progress) {
    lv_bar_set_value(bar, progress, LV_ANIM_OFF);
    shown_progress = progress;
  }
}

void ptr_panel_open() {
  if (panel) return;
  close_requested = restart_requested = false;
  shown_step = shown_problem = shown_progress = -1;
  panel = lv_obj_create(lv_scr_act());  // on the screen (not the top layer) so "shot" sees it
  lv_obj_remove_style_all(panel);
  lv_obj_set_size(panel, LV_HOR_RES, LV_VER_RES);
  lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(panel, COLOR_BG_TOP, 0);
  lv_obj_set_style_bg_grad_color(panel, COLOR_BG_BOTTOM, 0);
  lv_obj_set_style_bg_grad_dir(panel, LV_GRAD_DIR_VER, 0);
  lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
  add_corner_sprigs(panel);
  make_page_title(panel, TITLE_POINTER, 6, false);

  step_lbl = make_label(panel, COLOR_TEXT_SOFT);
  lv_obj_set_width(step_lbl, 200);
  lv_obj_set_style_text_align(step_lbl, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(step_lbl, LV_ALIGN_TOP_MID, 0, 42);

  symbol = make_label(panel, COLOR_TITLE);
  lv_obj_set_style_text_font(symbol, &lv_font_montserrat_28, 0);
  lv_obj_set_width(symbol, 200);
  lv_obj_set_style_text_align(symbol, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(symbol, LV_ALIGN_TOP_MID, 0, 66);

  instr = make_label(panel, COLOR_TEXT);
  lv_obj_set_style_text_font(instr, &lv_font_montserrat_20, 0);
  lv_obj_set_width(instr, 210);
  lv_label_set_long_mode(instr, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(instr, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(instr, LV_ALIGN_TOP_MID, 0, 104);

  hint = make_label(panel, COLOR_TEXT_SOFT);
  lv_obj_set_width(hint, 210);
  lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(hint, LV_ALIGN_TOP_MID, 0, 158);

  bar = lv_bar_create(panel);
  lv_obj_set_size(bar, 150, 8);
  lv_bar_set_range(bar, 0, 100);
  lv_obj_set_style_bg_color(bar, COLOR_PANEL, LV_PART_MAIN);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_border_color(bar, COLOR_BORDER, LV_PART_MAIN);
  lv_obj_set_style_border_width(bar, 1, LV_PART_MAIN);
  lv_obj_set_style_bg_color(bar, COLOR_ACTIVE, LV_PART_INDICATOR);
  lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 204);

  btn_left = make_oak_button(panel, 100, 30, "", &btn_left_lbl);
  lv_obj_add_event_cb(btn_left, on_left, LV_EVENT_CLICKED, nullptr);
  btn_right = make_oak_button(panel, 80, 30, LABEL_DONE, &btn_right_lbl);
  lv_obj_add_event_cb(btn_right, on_right, LV_EVENT_CLICKED, nullptr);

  air_cal_start();
  refresh(air_cal_status());
  Serial.println("[ui] pointer calibration open");
}

void ptr_panel_close() {
  if (!panel) return;
  air_cal_cancel();  // keeps the old settings unless it finished
  lv_obj_del(panel);
  panel = nullptr;
  Serial.println("[ui] pointer calibration closed");
}

bool ptr_panel_is_open() { return panel != nullptr; }

void ptr_panel_poll() {
  if (!panel) {
    // A board that was never calibrated: offer it the first time Air is switched on
    if (!prompted && air_enabled() && !air_pointer_set()) {
      prompted = true;
      ptr_panel_open();
    }
    return;
  }
  if (close_requested) {
    ptr_panel_close();
    return;
  }
  if (restart_requested) {
    restart_requested = false;
    air_cal_start();
  }
  AirCalStatus st = air_cal_status();
  if (st.step == CAL_OFF) st.step = CAL_STILL;  // just started: the motion task picks it up
  refresh(st);
}
