#include "sensors.h"

#include "board.h"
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

// Days since 1970-01-01 of a proleptic Gregorian date (Howard Hinnant's days_from_civil); newlib has no timegm().
int64_t days_from_civil(int y, int m, int d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const int yoe = int(y - era * 400);
  const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

}  // namespace

esp_err_t init() {
  ESP_RETURN_ON_ERROR(add(0x44, s_sht40), kTag, "sht40");
  ESP_RETURN_ON_ERROR(add(0x55, s_gauge), kTag, "bq27220");
  ESP_RETURN_ON_ERROR(add(0x51, s_rtc), kTag, "pcf8563");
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
  utc = std::time_t(days_from_civil(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday) * 86400 + t.tm_hour * 3600 +
                    t.tm_min * 60 + t.tm_sec);
  return true;
}

bool rtc_write(std::time_t utc) {
  std::tm t = {};
  gmtime_r(&utc, &t);
  return pcf8563_set_time(s_rtc, t);
}

}  // namespace sensors
