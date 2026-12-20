#include "imu.h"
#include "board_pins.h"
#include <Arduino.h>
#include <Wire.h>
#include "i2c_bus.h"

// QMI8658 registers
static const uint8_t REG_WHO_AM_I = 0x00;  // expect 0x05
static const uint8_t REG_CTRL1 = 0x02;
static const uint8_t REG_CTRL2 = 0x03;     // accel
static const uint8_t REG_CTRL3 = 0x04;     // gyro
static const uint8_t REG_CTRL7 = 0x08;     // sensor enable
static const uint8_t REG_AX_L = 0x35;      // AX..GZ: 12 bytes
static const uint8_t REG_RESET = 0x60;

static const float ACC_SCALE = 4.0f / 32768.0f;
static const float GYR_SCALE = 512.0f / 32768.0f;

static bool wr(uint8_t reg, uint8_t val) {
  I2CLock lock;
  Wire.beginTransmission(QMI8658_ADDR);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

static bool rd(uint8_t reg, uint8_t *buf, uint8_t len) {
  I2CLock lock;
  Wire.beginTransmission(QMI8658_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)QMI8658_ADDR, len) != len) return false;
  for (uint8_t i = 0; i < len; i++) buf[i] = Wire.read();
  return true;
}

bool imu_begin() {
  wr(REG_RESET, 0xB0);
  delay(20);
  uint8_t id = 0;
  if (!rd(REG_WHO_AM_I, &id, 1) || id != 0x05) {
    Serial.printf("[imu] QMI8658 not found (id=0x%02X)\n", id);
    return false;
  }
  wr(REG_CTRL1, 0x40);  // register address auto-increment, little endian
  wr(REG_CTRL2, 0x15);  // accel ±4 g, ODR ~224 Hz
  wr(REG_CTRL3, 0x55);  // gyro ±512 dps, ODR ~224 Hz
  wr(REG_CTRL7, 0x03);  // enable accel + gyro
  delay(30);
  Serial.println("[imu] QMI8658 ready");
  return true;
}

bool imu_read(ImuSample &s) {
  uint8_t b[12];
  if (!rd(REG_AX_L, b, sizeof(b))) return false;
  int16_t v[6];
  for (int i = 0; i < 6; i++) v[i] = (int16_t)(b[2 * i] | (b[2 * i + 1] << 8));
  s.ax = v[0] * ACC_SCALE;
  s.ay = v[1] * ACC_SCALE;
  s.az = v[2] * ACC_SCALE;
  s.gx = v[3] * GYR_SCALE;
  s.gy = v[4] * GYR_SCALE;
  s.gz = v[5] * GYR_SCALE;
  return true;
}

void imu_sleep() { wr(REG_CTRL7, 0x00); }
