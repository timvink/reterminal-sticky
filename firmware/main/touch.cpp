#include "touch.h"

#include <algorithm>

#include "board.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gt911.h"
#include "orientation.h"

namespace touch {
namespace {

constexpr char kTag[] = "touch";
i2c_master_bus_handle_t s_bus = nullptr;
GT911 s_gt911;
bool s_down = false;
int s_x = 0, s_y = 0;

// Seeed's verified mapping (sticky_touch.cpp) from the GT911's 800x480 report to their screen orientation, then
// rotated to ours (orientation.h).
void to_canvas(uint16_t tx, uint16_t ty, int &x, int &y) {
  const uint32_t mx = std::min<uint16_t>(tx, 800), my = std::min<uint16_t>(ty, 480);
  const int portrait_x = int((mx * 479 + 400) / 800);
  const int portrait_y = int(((480 - my) * 799 + 240) / 480);
  x = portrait_y;
  y = 479 - portrait_x;
  if (!orientation::kRotate180) {
    x = 799 - x;
    y = 479 - y;
  }
}

}  // namespace

esp_err_t init() {
  gpio_hold_dis(pin::kTouchPower);
  gpio_hold_dis(pin::kTouchReset);
  gpio_set_direction(pin::kTouchPower, GPIO_MODE_OUTPUT);
  gpio_set_level(pin::kTouchPower, 1);
  vTaskDelay(pdMS_TO_TICKS(50));
  if (s_bus == nullptr) {
    i2c_master_bus_config_t bus = {};
    bus.i2c_port = I2C_NUM_0;
    bus.sda_io_num = pin::kTouchSda;
    bus.scl_io_num = pin::kTouchScl;
    bus.clk_source = I2C_CLK_SRC_DEFAULT;
    bus.glitch_ignore_cnt = 7;
    bus.flags.enable_internal_pullup = 1;
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus, &s_bus), kTag, "bus");
  }
  if (!s_gt911.begin(pin::kTouchInt, pin::kTouchReset, 800, 480, s_bus)) {
    ESP_LOGE(kTag, "GT911 not found");
    return ESP_ERR_NOT_FOUND;
  }
  uint16_t w = 0, h = 0;
  s_gt911.readResolution(w, h);
  ESP_LOGI(kTag, "GT911 at 0x%02x, %ux%u, INT active %s", s_gt911.address(), w, h,
           int_active_level() ? "high" : "low");
  s_down = false;
  return ESP_OK;
}

void power_off() {
  s_gt911.deinit();
  gpio_set_level(pin::kTouchReset, 0);
  gpio_set_level(pin::kTouchPower, 0);
}

bool poll_tap(int &x, int &y) {
  GTPoint p = {};
  const int8_t n = s_gt911.read_points(&p, 1);
  if (n > 0) {
    if (!s_down) to_canvas(p.x, p.y, s_x, s_y);
    s_down = true;
  } else if (n == 0 && s_down) {
    s_down = false;
    x = s_x;
    y = s_y;
    ESP_LOGI(kTag, "Tap at %d,%d", x, y);
    return true;
  }
  return false;
}

int int_active_level() {
  uint8_t module_switch1 = 0;
  if (!s_gt911.readRegisters(0x804D, &module_switch1, 1)) return 0;
  // Bits 0-1: 0 rising edge, 1 falling edge, 2 low level, 3 high level.
  const uint8_t trigger = module_switch1 & 0x03;
  return trigger == 0 || trigger == 3 ? 1 : 0;
}

bool wait_idle() {
  const int idle = 1 - int_active_level();
  int stable_ms = 0;
  for (int t = 0; t < 2000 && stable_ms < 100; t += 10) {
    GTPoint p;
    s_gt911.read_points(&p, 1);  // reads and clears the status, which releases INT
    stable_ms = gpio_get_level(pin::kTouchInt) == idle ? stable_ms + 10 : 0;
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  ESP_LOGI(kTag, "INT %s", stable_ms >= 100 ? "idle" : "still active");
  return stable_ms >= 100;
}

bool enter_gesture_mode() { return s_gt911.enterGestureMode(); }

}  // namespace touch
