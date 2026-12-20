#include "air_mouse.h"
#include "imu.h"
#include "ble_hid.h"
#include <Arduino.h>
#include <Preferences.h>
#include <math.h>

// ---- Tuning ----
static const float SAMPLE_HZ = 200.0f;
static const uint32_t SEND_EVERY_MS = 10;  // pointer report rate (100 Hz)
static const float DEADZONE_DPS = 2.5f;    // ignore hand tremor below this
static const float SMOOTHING = 0.15f;      // 0..1, lower = smoother (filters ~8-12 Hz hand shake)
static const float GAIN_SLOW = 6.0f;       // pixels per degree when moving slowly
static const float GAIN_FAST = 18.0f;      // pixels per degree on quick flicks
static const float FAST_DPS = 120.0f;      // speed where GAIN_FAST is reached
static const float STILL_DPS = 3.0f;       // "not moving" threshold for drift calibration
static const int STILL_SAMPLES = 200;      // ~1 s of stillness to (re)measure drift
static const float MOTION_DPS = 30.0f;     // turning faster than this counts as use (deep rest)

// Pointer calibration
static const float CAL_ANGLE_DEG = 25.0f;     // how far each tilt/turn must go
static const float CAL_SETTLE_DPS = 20.0f;    // below this the movement has finished...
static const int CAL_SETTLE_SAMPLES = 50;     // ...for this long (0.25 s)
static const uint32_t CAL_STEP_MS = 20000;    // give up on a step after this
static const float CAL_CLEAR = 1.5f;          // the wanted movement must beat the other this much
static const float CAL_KEEP_DEG = 15.0f;      // ...and still be this far once the hand stops (not a nod)

static volatile bool s_enabled = false;
static volatile bool s_calibrated = false;
static volatile uint32_t s_freeze_until = 0;
static volatile uint32_t s_last_motion = 0;
static AirConfig s_cfg = {5, {1, 0, 0}, false, false};
static bool s_pointer_set = false;
static Preferences prefs;

struct Vec3 {
  float x, y, z;
};
static inline float dot(const Vec3 &a, const Vec3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline float norm(const Vec3 &a) { return sqrtf(dot(a, a)); }
static inline Vec3 scale(const Vec3 &a, float k) { return {a.x * k, a.y * k, a.z * k}; }
static inline Vec3 sub(const Vec3 &a, const Vec3 &b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static inline Vec3 add(const Vec3 &a, const Vec3 &b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }

// Drift measurement, kept through deep rest (RTC memory)
RTC_DATA_ATTR static Vec3 s_rtc_bias;
RTC_DATA_ATTR static bool s_rtc_bias_ok = false;
static Vec3 s_bias = {0, 0, 0};
static Vec3 s_up = {0, 0, 0};  // latest smoothed gravity ("up"), for the cfg printout

// Calibration state: the UI starts and reads it, the motion task runs it
static volatile AirCalStep s_cal_step = CAL_OFF;
static volatile AirCalProblem s_cal_problem = CAL_OK;
static volatile float s_cal_progress = 0;
static volatile bool s_cal_restart = false;
static volatile bool s_cal_save_pending = false;  // finished: save from the main loop
static portMUX_TYPE s_cal_mux = portMUX_INITIALIZER_UNLOCKED;

// Test hook: a pretend rotation added to the real gyro readings (serial "gyro x y z ms")
static struct {
  volatile uint32_t until;
  float x, y, z;
} s_fake;

static float speed_multiplier() {
  // speed 1..9 -> 0.4x .. 2.5x (5 = 1x)
  static const float table[10] = {1, 0.4f, 0.55f, 0.7f, 0.85f, 1.0f, 1.25f, 1.6f, 2.0f, 2.5f};
  uint8_t s = s_cfg.speed < 1 ? 1 : (s_cfg.speed > 9 ? 9 : s_cfg.speed);
  return table[s];
}

static float apply_gain(float rate_dps) {
  float a = fabsf(rate_dps);
  if (a < DEADZONE_DPS) return 0;
  a -= DEADZONE_DPS;
  float t = a / FAST_DPS;
  if (t > 1) t = 1;
  float gain = GAIN_SLOW + (GAIN_FAST - GAIN_SLOW) * t;
  float px_per_s = a * gain * speed_multiplier();
  return rate_dps < 0 ? -px_per_s : px_per_s;
}

// ---------------- Calibration (runs in the motion task) ----------------
static struct {
  uint32_t step_start;
  int count;            // samples in the current stretch (still / settling)
  Vec3 gyro_sum;
  Vec3 tilt;            // rotation so far around horizontal axes, degrees (a vector)
  float turn;           // rotation so far around "up", degrees
  bool settling;        // the movement went far enough: wait for it to stop
  Vec3 tilt_up, tilt_down;
} cal;

static void cal_set(AirCalStep step, AirCalProblem problem = CAL_OK) {
  cal.step_start = millis();
  cal.count = 0;
  cal.gyro_sum = {0, 0, 0};
  cal.tilt = {0, 0, 0};
  cal.turn = 0;
  cal.settling = false;
  s_cal_progress = 0;
  s_cal_problem = problem;
  s_cal_step = step;
  static const char *names[] = {"off", "hold still", "tilt up", "tilt down", "turn left", "done", "failed"};
  Serial.printf("[air] calibration: %s\n", names[step]);
}

static void cal_sample(const Vec3 &gyro, const Vec3 &grav, float dt) {
  if (s_cal_restart) {
    s_cal_restart = false;
    cal_set(CAL_STILL);
  }
  AirCalStep step = s_cal_step;
  if (step == CAL_OFF || step >= CAL_DONE) return;
  if (millis() - cal.step_start > CAL_STEP_MS) {
    cal_set(CAL_FAILED, CAL_TIMEOUT);
    return;
  }

  if (step == CAL_STILL) {
    // Measure the drift. Before the first measurement the drift may be large.
    float limit = s_calibrated ? STILL_DPS * 2 : 8.0f;
    Vec3 ref = s_calibrated ? s_bias : Vec3{0, 0, 0};
    if (norm(sub(gyro, ref)) > limit) {
      if (cal.count > 20) s_cal_problem = CAL_MOVED;
      cal.count = 0;
      cal.gyro_sum = {0, 0, 0};
      s_cal_progress = 0;
      return;
    }
    cal.gyro_sum = add(cal.gyro_sum, gyro);
    s_cal_progress = (float)++cal.count / STILL_SAMPLES;
    if (cal.count >= STILL_SAMPLES) {
      s_bias = scale(cal.gyro_sum, 1.0f / cal.count);
      s_calibrated = true;
      Serial.printf("[air] calibration: drift %.2f %.2f %.2f dps\n", s_bias.x, s_bias.y, s_bias.z);
      cal_set(CAL_UP);
    }
    return;
  }

  float gn = norm(grav);
  if (gn < 0.3f) return;
  Vec3 up = scale(grav, 1.0f / gn);
  Vec3 w = sub(gyro, s_bias);
  float w_up = dot(w, up);
  Vec3 w_flat = sub(w, scale(up, w_up));  // rotation around horizontal axes (tilting)

  if (cal.settling) {  // far enough: keep adding until the hand stops, then judge it
    cal.tilt = add(cal.tilt, scale(w_flat, dt));
    cal.turn += w_up * dt;
    cal.count = norm(w) < CAL_SETTLE_DPS ? cal.count + 1 : 0;
    if (cal.count < CAL_SETTLE_SAMPLES) return;
    float tilt = norm(cal.tilt), turn = fabsf(cal.turn);
    if ((step == CAL_LEFT ? turn : tilt) < CAL_KEEP_DEG) return cal_set(step, CAL_TOO_QUICK);  // went back
    if (step == CAL_UP) {
      if (tilt < turn * CAL_CLEAR) return cal_set(CAL_UP, CAL_TURNED);
      cal.tilt_up = cal.tilt;
      cal_set(CAL_DOWN);
    } else if (step == CAL_DOWN) {
      if (tilt < turn * CAL_CLEAR) return cal_set(CAL_DOWN, CAL_TURNED);
      if (dot(cal.tilt, cal.tilt_up) > -0.5f * tilt * norm(cal.tilt_up)) return cal_set(CAL_DOWN, CAL_SAME_WAY);
      cal.tilt_down = cal.tilt;
      cal_set(CAL_LEFT);
    } else if (step == CAL_LEFT) {
      if (turn < tilt * CAL_CLEAR) return cal_set(CAL_LEFT, CAL_TILTED);
      // Tilting up turns the remote around this axis; tilting down, the opposite way
      Vec3 axis = sub(cal.tilt_up, cal.tilt_down);
      float an = norm(axis);
      AirConfig c = s_cfg;
      c.axis[0] = axis.x / an;
      c.axis[1] = axis.y / an;
      c.axis[2] = axis.z / an;
      c.invert_x = cal.turn < 0;  // turning left is counter-clockwise from above
      c.invert_y = false;
      portENTER_CRITICAL(&s_cal_mux);
      s_cfg = c;  // used from the next sample on; saved to flash from the main loop
      portEXIT_CRITICAL(&s_cal_mux);
      Serial.printf("[air] calibration: axis %.2f %.2f %.2f, left turn %.0f deg\n", c.axis[0], c.axis[1],
                    c.axis[2], cal.turn);
      s_cal_save_pending = true;
      cal_set(CAL_DONE);
    }
    return;
  }

  cal.tilt = add(cal.tilt, scale(w_flat, dt));
  cal.turn += w_up * dt;
  float done = step == CAL_LEFT ? fabsf(cal.turn) : norm(cal.tilt);
  float other = step == CAL_LEFT ? norm(cal.tilt) : fabsf(cal.turn);
  if (other >= CAL_ANGLE_DEG && other > done) return cal_set(step, step == CAL_LEFT ? CAL_TILTED : CAL_TURNED);
  s_cal_progress = fminf(done / CAL_ANGLE_DEG, 1.0f);
  if (done >= CAL_ANGLE_DEG) {
    cal.settling = true;
    cal.count = 0;
  }
}

static void air_task(void *) {
  Vec3 &bias = s_bias;
  Vec3 grav = {0, 0, 0};
  Vec3 still_sum = {0, 0, 0};
  int still_count = 0;
  bool have_grav = false;
  float acc_x = 0, acc_y = 0;  // sub-pixel remainders
  float yaw_f = 0, pitch_f = 0;  // smoothed rates
  uint32_t last_send = millis();
  const float dt = 1.0f / SAMPLE_HZ;

  TickType_t wake = xTaskGetTickCount();
  for (;;) {
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(5));
    ImuSample s;
    if (!imu_read(s)) continue;
    if ((int32_t)(millis() - s_fake.until) < 0) {
      s.gx += s_fake.x;
      s.gy += s_fake.y;
      s.gz += s_fake.z;
    }
    Vec3 gyro = {s.gx, s.gy, s.gz};
    Vec3 acc = {s.ax, s.ay, s.az};

    // Smoothed gravity direction (what "up" is right now)
    if (!have_grav) {
      grav = acc;
      have_grav = true;
    } else {
      grav = {grav.x + 0.03f * (acc.x - grav.x), grav.y + 0.03f * (acc.y - grav.y),
              grav.z + 0.03f * (acc.z - grav.z)};
    }
    s_up = grav;

    // Pointer calibration: no pointing meanwhile
    if (s_cal_step != CAL_OFF && s_cal_step < CAL_DONE) {
      cal_sample(gyro, grav, dt);
      acc_x = acc_y = 0;
      yaw_f = pitch_f = 0;
      still_sum = {0, 0, 0};
      still_count = 0;
      last_send = millis();
      continue;
    }

    // Gyro drift: whenever the board sits still for ~1 s, re-measure it
    Vec3 raw_motion = sub(gyro, bias);
    if (s_calibrated && norm(raw_motion) > MOTION_DPS) s_last_motion = millis();
    bool still = fabsf(raw_motion.x) < STILL_DPS && fabsf(raw_motion.y) < STILL_DPS &&
                 fabsf(raw_motion.z) < STILL_DPS;
    if (!s_calibrated) still = norm(gyro) < 8.0f;  // first time: bias may be large
    if (still) {
      still_sum = {still_sum.x + gyro.x, still_sum.y + gyro.y, still_sum.z + gyro.z};
      if (++still_count >= STILL_SAMPLES) {
        Vec3 avg = scale(still_sum, 1.0f / still_count);
        bias = s_calibrated ? Vec3{bias.x * 0.5f + avg.x * 0.5f, bias.y * 0.5f + avg.y * 0.5f,
                                   bias.z * 0.5f + avg.z * 0.5f}
                            : avg;
        if (!s_calibrated) {
          Serial.printf("[air] calibrated, drift %.2f %.2f %.2f dps\n", bias.x, bias.y, bias.z);
        }
        s_calibrated = true;
        still_sum = {0, 0, 0};
        still_count = 0;
      }
    } else {
      still_sum = {0, 0, 0};
      still_count = 0;
    }

    if (!s_enabled || !s_calibrated || !ble_hid_connected()) {
      acc_x = acc_y = 0;
      yaw_f = pitch_f = 0;
      last_send = millis();
      continue;
    }

    // Briefly frozen (e.g. a click switch was just pressed): drop the motion
    if ((int32_t)(millis() - s_freeze_until) < 0) {
      acc_x = acc_y = 0;
      yaw_f = pitch_f = 0;
      continue;
    }

    // Turning left/right = rotation around "up"; tilting = rotation around the
    // board's horizontal "right" axis. Using gravity keeps this correct even
    // when the remote is held at an angle.
    Vec3 w = sub(gyro, bias);
    float gn = norm(grav);
    if (gn < 0.3f) continue;
    Vec3 up = scale(grav, 1.0f / gn);
    portENTER_CRITICAL(&s_cal_mux);
    Vec3 axis = {s_cfg.axis[0], s_cfg.axis[1], s_cfg.axis[2]};
    portEXIT_CRITICAL(&s_cal_mux);
    Vec3 right = sub(axis, scale(up, dot(axis, up)));
    float rn = norm(right);
    if (rn < 0.2f) continue;  // pointing straight up/down: no sensible horizon
    right = scale(right, 1.0f / rn);

    float yaw_rate = dot(w, up);       // + = turning left (counter-clockwise from above)
    float pitch_rate = dot(w, right);  // + = tip tilting up

    yaw_f += SMOOTHING * (yaw_rate - yaw_f);
    pitch_f += SMOOTHING * (pitch_rate - pitch_f);

    float vx = -apply_gain(yaw_f);
    float vy = -apply_gain(pitch_f);
    if (s_cfg.invert_x) vx = -vx;
    if (s_cfg.invert_y) vy = -vy;
    acc_x += vx * dt;
    acc_y += vy * dt;

    uint32_t now = millis();
    if (now - last_send >= SEND_EVERY_MS) {
      last_send = now;
      int dx = (int)acc_x, dy = (int)acc_y;
      if (dx || dy) {
        acc_x -= dx;
        acc_y -= dy;
        mouse_move(dx, dy);
      }
    }
  }
}

void air_print_config() {
  Serial.printf("[cfg] speed=%d axis=%.2f,%.2f,%.2f invert_x=%d invert_y=%d pointer %s (up now %.2f,%.2f,%.2f)\n",
                s_cfg.speed, s_cfg.axis[0], s_cfg.axis[1], s_cfg.axis[2], s_cfg.invert_x, s_cfg.invert_y,
                s_pointer_set ? "set" : "never calibrated", s_up.x, s_up.y, s_up.z);
}

void air_begin() {
  prefs.begin("airmouse", false);
  s_cfg.speed = prefs.getUChar("speed", 5);
  float axis[3];
  if (prefs.isKey("axis") && prefs.getBytes("axis", axis, sizeof(axis)) == sizeof(axis)) {
    memcpy(s_cfg.axis, axis, sizeof(axis));
    s_pointer_set = true;
  } else {
    // Before calibration existed: a choice of the board's X or Y axis ("swap")
    bool right_is_y = prefs.getBool("right_y", false);
    s_cfg.axis[0] = right_is_y ? 0 : 1;
    s_cfg.axis[1] = right_is_y ? 1 : 0;
    s_cfg.axis[2] = 0;
  }
  s_cfg.invert_x = prefs.getBool("inv_x", false);
  s_cfg.invert_y = prefs.getBool("inv_y", false);
  // Older firmware: someone fixed the directions by hand (swap/invx/invy), so it points right
  if (!s_pointer_set) s_pointer_set = s_cfg.axis[1] != 0 || s_cfg.invert_x || s_cfg.invert_y;
  air_print_config();
  if (s_rtc_bias_ok) {  // woke from deep rest: the drift measured before still holds
    s_bias = s_rtc_bias;
    s_calibrated = true;
    s_rtc_bias_ok = false;
  }
  xTaskCreatePinnedToCore(air_task, "air", 4096, nullptr, 5, nullptr, 1);
}

void air_set_enabled(bool on) {
  s_enabled = on;
  Serial.printf("[air] %s\n", on ? "ON" : "OFF");
}
bool air_enabled() { return s_enabled; }
void air_toggle() { air_set_enabled(!s_enabled); }
bool air_calibrated() { return s_calibrated; }
void air_freeze(uint32_t ms) { s_freeze_until = millis() + ms; }

AirConfig air_get_config() { return s_cfg; }

// The pointer directions are saved once they've been set (calibration, swap, invx/invy);
// until then a board counts as never calibrated.
static void save_config(bool pointer_changed) {
  prefs.putUChar("speed", s_cfg.speed);
  if (pointer_changed) s_pointer_set = true;
  if (!s_pointer_set) return;
  prefs.putBytes("axis", s_cfg.axis, sizeof(s_cfg.axis));
  prefs.putBool("inv_x", s_cfg.invert_x);
  prefs.putBool("inv_y", s_cfg.invert_y);
}

void air_set_config(const AirConfig &c) {
  AirConfig n = c;
  if (n.speed < 1) n.speed = 1;
  if (n.speed > 9) n.speed = 9;
  bool pointer_changed = memcmp(n.axis, s_cfg.axis, sizeof(n.axis)) || n.invert_x != s_cfg.invert_x ||
                         n.invert_y != s_cfg.invert_y;
  portENTER_CRITICAL(&s_cal_mux);
  s_cfg = n;
  portEXIT_CRITICAL(&s_cal_mux);
  save_config(pointer_changed);
  air_print_config();
}

void air_forget_pointer() {
  for (const char *key : {"axis", "right_y", "inv_x", "inv_y"})
    if (prefs.isKey(key)) prefs.remove(key);
  AirConfig c = s_cfg;
  c.axis[0] = 1;
  c.axis[1] = c.axis[2] = 0;
  c.invert_x = c.invert_y = false;
  portENTER_CRITICAL(&s_cal_mux);
  s_cfg = c;
  portEXIT_CRITICAL(&s_cal_mux);
  s_pointer_set = false;
  air_print_config();
}

void air_swap_axis() {
  AirConfig c = s_cfg;
  bool was_x = fabsf(c.axis[0]) >= fabsf(c.axis[1]);
  c.axis[0] = was_x ? 0 : 1;
  c.axis[1] = was_x ? 1 : 0;
  c.axis[2] = 0;
  air_set_config(c);
}

uint32_t air_last_motion_ms() { return s_last_motion; }

void air_fake_rotation(float x, float y, float z, uint32_t ms) {
  s_fake.x = x;
  s_fake.y = y;
  s_fake.z = z;
  s_fake.until = millis() + ms;
}

void air_save_for_rest() {
  s_rtc_bias = s_bias;
  s_rtc_bias_ok = s_calibrated;
}

void air_cal_start() {
  s_cal_restart = true;  // the motion task starts it with the next sample
  s_cal_step = CAL_STILL;
  s_cal_progress = 0;
  s_cal_problem = CAL_OK;
}

void air_cal_cancel() {
  if (s_cal_step == CAL_OFF) return;
  bool finished = s_cal_step == CAL_DONE;
  s_cal_step = CAL_OFF;
  if (finished) return;
  Serial.println("[air] calibration cancelled; settings unchanged");
}

AirCalStatus air_cal_status() {
  AirCalStatus st = {s_cal_step, s_cal_progress, s_cal_problem};
  if (s_cal_save_pending) {  // finished: keep it
    s_cal_save_pending = false;
    save_config(true);
    air_print_config();
  }
  return st;
}

bool air_pointer_set() { return s_pointer_set; }
