// The sensor bus: SHT40 (room temperature, for the panel's waveform), BQ27220 (battery), PCF8563 (clock) and
// LSM6DS3TR-C (which way up the Sticky hangs).
#pragma once

#include <cstdint>
#include <ctime>

#include "esp_err.h"

namespace sensors {

esp_err_t init();

// SHT40, in degrees C.
bool room_temperature(float &celsius);

// The gauge's stock profile assumes a 10 mOhm sense resistor, but the board has 100 mOhm (R46): its mA and mAh
// registers read 10x too high, so these are its raw values divided by 10, which gives 0.1 mA resolution.
struct Battery {
  int millivolts;
  float current_ma;     // signed: negative while discharging
  int state_of_charge;  // percent
  float remaining_mah;
};
bool battery(Battery &out);

// The PCF8563 in UTC. False if its clock lost integrity (low-voltage flag) or the bus failed.
bool rtc_read(std::time_t &utc);
bool rtc_write(std::time_t utc);

// The accelerometer, in g. Its 4D orientation interrupt (pin::kImuInt, active low) wakes the chip when the Sticky is
// turned; clear_rotation_interrupt() releases it.
bool gravity(float &x, float &y, float &z);
void clear_rotation_interrupt();
bool imu_ready();

}  // namespace sensors
