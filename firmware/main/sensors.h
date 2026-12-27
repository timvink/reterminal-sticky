// The sensor bus: SHT40 (room temperature, for the panel's waveform), BQ27220 (battery) and PCF8563 (clock).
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
  float current_ma;          // signed: negative while discharging
  float average_current_ma;  // the gauge's own filtered average
  int state_of_charge;       // percent
  float remaining_mah;
  float full_mah;
  int raw_coulomb_count;     // register 0x22, for the power measurements
  uint16_t status;           // BatteryStatus flags
};
bool battery(Battery &out);

// The PCF8563 in UTC. False if its clock lost integrity (low-voltage flag) or the bus failed.
bool rtc_read(std::time_t &utc);
bool rtc_write(std::time_t utc);

}  // namespace sensors
