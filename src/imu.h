#pragma once
#include <stdint.h>

struct ImuSample {
  float ax, ay, az;  // g
  float gx, gy, gz;  // degrees per second
};

// Starts the on-board QMI8658 (accel ±4 g, gyro ±512 dps, ~224 Hz).
bool imu_begin();
bool imu_read(ImuSample &s);
void imu_sleep();  // both sensors off (before deep rest; imu_begin() starts them again)
