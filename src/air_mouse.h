// Turns the motion sensor into pointer movement.
#pragma once
#include <stdint.h>

struct AirConfig {
  uint8_t speed;   // 1 (slow) .. 9 (fast)
  float axis[3];   // board direction the remote turns around when its tip tilts up
                   // (learned by the calibration; differs with how the chip is mounted)
  bool invert_x;
  bool invert_y;
};

// Starts the 200 Hz motion task. Call after imu_begin() and ble_hid_begin().
void air_begin();

void air_set_enabled(bool on);
bool air_enabled();
void air_toggle();

// Ignore motion for a short time, so pressing a switch doesn't jerk the pointer.
void air_freeze(uint32_t ms);

// True once the gyro drift has been measured (board held still ~1 s).
bool air_calibrated();

AirConfig air_get_config();
void air_set_config(const AirConfig &c);  // also saves to flash
void air_swap_axis();                     // serial "swap": the other of the board's X/Y axes
void air_print_config();

// When the remote last moved on purpose (millis), for deep rest.
uint32_t air_last_motion_ms();
// Before deep rest: keep the drift measurement in RTC memory, so pointing works at once
// after waking.
void air_save_for_rest();

// Test hook: add a pretend rotation (degrees/s, board axes) for `ms` (serial "gyro x y z ms").
void air_fake_rotation(float x, float y, float z, uint32_t ms);

// ---- Pointer calibration ----
// Learns which way the remote's tip tilts and turns, so pointing works however the
// motion chip sits on the board. Steps: hold still, tilt the tip up, tilt it down, turn
// it left. The result is saved when it finishes.
enum AirCalStep : uint8_t { CAL_OFF, CAL_STILL, CAL_UP, CAL_DOWN, CAL_LEFT, CAL_DONE, CAL_FAILED };
enum AirCalProblem : uint8_t { CAL_OK, CAL_MOVED, CAL_TURNED, CAL_TILTED, CAL_SAME_WAY, CAL_TOO_QUICK, CAL_TIMEOUT };
struct AirCalStatus {
  AirCalStep step;
  float progress;         // 0..1 within the step
  AirCalProblem problem;  // what went wrong last (shown as a hint; the step goes on)
};
void air_cal_start();
void air_cal_cancel();       // the saved settings stay as they were
AirCalStatus air_cal_status();
bool air_pointer_set();      // a calibration (or an older axis setting) has been saved
void air_forget_pointer();   // back to "never calibrated" (serial "calibrate reset")
