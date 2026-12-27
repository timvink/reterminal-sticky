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
i2c_master_dev_handle_t s_sht40 = nullptr, s_gauge = nullptr, s_rtc = nullptr;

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

}  // namespace

esp_err_t init() {
  ESP_RETURN_ON_ERROR(add(0x44, s_sht40), kTag, "sht40");
  ESP_RETURN_ON_ERROR(add(0x55, s_gauge), kTag, "bq27220");
  ESP_RETURN_ON_ERROR(add(0x51, s_rtc), kTag, "pcf8563");
  // The PCF8563 puts out 32 kHz after power-up, into a 10K pull-up: about 0.16 mA for nothing.
  if (!pcf8563_disable_clkout(s_rtc)) ESP_LOGW(kTag, "RTC clock output not disabled");
  // The IMU isn't used: accelerometer and gyroscope to power-down (CTRL1_XL, CTRL2_G), whatever earlier firmware set.
  i2c_master_dev_handle_t imu;
  if (add(0x6A, imu) == ESP_OK) {
    const uint8_t off[][2] = {{0x10, 0x00}, {0x11, 0x00}};
    for (const auto &w : off) i2c_master_transmit(imu, w, 2, kTimeoutMs);
    i2c_master_bus_rm_device(imu);
  }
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
  uint16_t v, i, avg, soc, rem, full, raw, status;
  if (!gauge_word(0x08, v) || !gauge_word(0x0C, i) || !gauge_word(0x14, avg) || !gauge_word(0x2C, soc) ||
      !gauge_word(0x10, rem) || !gauge_word(0x12, full) || !gauge_word(0x22, raw) || !gauge_word(0x0A, status))
    return false;
  out = {v, int16_t(i) / 10.0f, int16_t(avg) / 10.0f, soc, rem / 10.0f, full / 10.0f, int16_t(raw), status};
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
