#include "sensors.h"

#include "board.h"
#include "civil.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pcf8563.h"

namespace sensors {
namespace {

constexpr char kTag[] = "sensors";
constexpr int kTimeoutMs = 50;
i2c_master_dev_handle_t s_sht40 = nullptr, s_gauge = nullptr, s_rtc = nullptr, s_imu = nullptr;

esp_err_t add(uint8_t address, i2c_master_dev_handle_t &out) {
  i2c_device_config_t c = {};
  c.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  c.device_address = address;
  c.scl_speed_hz = 400000;
  return i2c_master_bus_add_device(board::sensor_bus(), &c, &out);
}

bool gauge_word(uint8_t reg, uint16_t &out) {
  uint8_t b[2];
  if (i2c_master_transmit_receive(s_gauge, &reg, 1, b, 2, kTimeoutMs) != ESP_OK) return false;
  out = uint16_t(b[0] | b[1] << 8);
  return true;
}

uint8_t crc8(const uint8_t *d, int n) {
  uint8_t crc = 0xFF;
  for (int i = 0; i < n; ++i) {
    crc ^= d[i];
    for (int b = 0; b < 8; ++b) crc = uint8_t(crc & 0x80 ? (crc << 1) ^ 0x31 : crc << 1);
  }
  return crc;
}

bool imu_reg(uint8_t reg, uint8_t *out, size_t n) {
  return s_imu && i2c_master_transmit_receive(s_imu, &reg, 1, out, n, kTimeoutMs) == ESP_OK;
}

// LSM6DS3TR-C: the accelerometer alone, in low-power mode at 26 Hz (some 10s of uA), with its 4D orientation
// detection on INT1 (GPIO7): latched, active low, so it wakes the chip from deep sleep when the Sticky is turned.
// Written at every boot: the IMU keeps its settings through deep sleep but not through a power cut.
bool imu_setup() {
  uint8_t who = 0;
  if (!imu_reg(0x0F, &who, 1) || who != 0x6A) return false;
  const uint8_t config[][2] = {
      {0x11, 0x00},  // CTRL2_G: gyroscope off
      {0x12, 0x64},  // CTRL3_C: BDU, INT active low (push-pull), address auto-increment
      {0x15, 0x10},  // CTRL6_C: accelerometer high-performance mode off (low power)
      {0x10, 0x20},  // CTRL1_XL: 26 Hz, +-2 g
      {0x59, 0xC0},  // TAP_THS_6D: 4D (portrait/landscape only), 60 degree threshold
      {0x58, 0x81},  // TAP_CFG: interrupts on, latched until D6D_SRC is read
      {0x5E, 0x04},  // MD1_CFG: 6D/4D change on INT1
  };
  for (const auto &w : config)
    if (i2c_master_transmit(s_imu, w, 2, kTimeoutMs) != ESP_OK) return false;
  return true;
}

}  // namespace

esp_err_t init() {
  ESP_RETURN_ON_ERROR(add(0x44, s_sht40), kTag, "sht40");
  ESP_RETURN_ON_ERROR(add(0x55, s_gauge), kTag, "bq27220");
  ESP_RETURN_ON_ERROR(add(0x51, s_rtc), kTag, "pcf8563");
  // The PCF8563 puts out 32 kHz after power-up, into a 10K pull-up: about 0.16 mA for nothing.
  if (!pcf8563_disable_clkout(s_rtc)) ESP_LOGW(kTag, "RTC clock output not disabled");
  if (add(0x6A, s_imu) != ESP_OK || !imu_setup()) ESP_LOGW(kTag, "No IMU: the layout won't follow the rotation");
  uint16_t design = 0;
  if (gauge_word(0x3C, design) && design != 7500)
    ESP_LOGW(kTag, "Gauge design capacity %u, not the stock 7500: battery figures may be off", design);
  return ESP_OK;
}

bool room_temperature(float &celsius) {
  const uint8_t measure = 0xFD;  // high precision, 8.3 ms
  uint8_t b[6];
  if (i2c_master_transmit(s_sht40, &measure, 1, kTimeoutMs) != ESP_OK) return false;
  vTaskDelay(pdMS_TO_TICKS(10));
  if (i2c_master_receive(s_sht40, b, sizeof b, kTimeoutMs) != ESP_OK || crc8(b, 2) != b[2]) return false;
  celsius = -45.0f + 175.0f * float(b[0] << 8 | b[1]) / 65535.0f;
  return true;
}

bool battery(Battery &out) {
  uint16_t v, i, soc, rem;
  if (!gauge_word(0x08, v) || !gauge_word(0x0C, i) || !gauge_word(0x2C, soc) || !gauge_word(0x10, rem)) return false;
  out = {v, int16_t(i) / 10.0f, soc, rem / 10.0f};
  return true;
}

bool rtc_read(std::time_t &utc) {
  std::tm t = {};
  if (!pcf8563_get_time(s_rtc, t)) return false;
  utc = utc_seconds(t);
  return true;
}

bool rtc_write(std::time_t utc) {
  std::tm t = {};
  gmtime_r(&utc, &t);
  return pcf8563_set_time(s_rtc, t);
}

}  // namespace sensors

namespace sensors {

bool gravity(float &x, float &y, float &z) {
  uint8_t b[6];
  if (!imu_reg(0x28, b, sizeof b)) return false;  // OUTX_L_XL ... OUTZ_H_XL
  constexpr float kG = 0.061f / 1000.0f;           // per LSB at +-2 g
  x = float(int16_t(b[0] | b[1] << 8)) * kG;
  y = float(int16_t(b[2] | b[3] << 8)) * kG;
  z = float(int16_t(b[4] | b[5] << 8)) * kG;
  return true;
}

void clear_rotation_interrupt() {
  uint8_t src;
  imu_reg(0x1D, &src, 1);  // D6D_SRC: reading it releases INT1
}

bool imu_ready() { return s_imu != nullptr; }

}  // namespace sensors
