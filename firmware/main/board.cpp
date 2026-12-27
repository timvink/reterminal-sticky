#include <initializer_list>
#include "board.h"

#include "driver/rtc_io.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace board {
namespace {

constexpr char kTag[] = "board";
i2c_master_bus_handle_t s_sensor_bus = nullptr;
bool s_woke = false;

// Every output that may be held through deep sleep.
constexpr gpio_num_t kHeld[] = {
    pin::kPowerHold, pin::kPowerLock, pin::kEpdPower, pin::kEpdReset, pin::kEpdCs, pin::kTouchPower,
    pin::kTouchReset, pin::kMicPower, pin::kSdPower, pin::kSdCs, pin::kBuzzer, pin::kChargeEnable,
};

void output(gpio_num_t pin, int level) {
  gpio_set_level(pin, level);  // preload, so the pin never glitches when it becomes an output
  gpio_config_t c = {};
  c.pin_bit_mask = 1ULL << pin;
  c.mode = GPIO_MODE_OUTPUT;
  gpio_config(&c);
  gpio_set_level(pin, level);
}

void hold(gpio_num_t pin, int level) {
  gpio_hold_dis(pin);
  output(pin, level);
  gpio_hold_en(pin);
}

bool any_button_down() {
  return gpio_get_level(pin::kButtonAi) == 0 || gpio_get_level(pin::kButtonUp) == 0 ||
         gpio_get_level(pin::kButtonDown) == 0;
}

}  // namespace

esp_err_t init() {
  s_woke = esp_reset_reason() == ESP_RST_DEEPSLEEP;
  if (s_woke) {
    // These were held high through deep sleep: drive them high before releasing the hold, so they never drop.
    for (gpio_num_t p : {pin::kPowerHold, pin::kPowerLock, pin::kEpdPower, pin::kEpdReset}) {
      gpio_set_direction(p, GPIO_MODE_OUTPUT);
      gpio_set_level(p, 1);
    }
  }
  gpio_deep_sleep_hold_dis();
  for (gpio_num_t p : kHeld) gpio_hold_dis(p);

  // Latch the 3.3 V rail: D high first, then a rising edge on the clock (low at reset by its strapping pull-down).
  output(pin::kPowerHold, 1);
  output(pin::kPowerLock, 1);

  output(pin::kChargeEnable, 0);
  // SD_CS has a 10K pull-up to the card's rail, which is off: high, it would feed 0.33 mA into it.
  output(pin::kSdCs, 0);
  output(pin::kSdPower, 0);
  output(pin::kMicPower, 0);
  output(pin::kBuzzer, 0);
  if (!s_woke) output(pin::kTouchPower, 0);

  gpio_config_t in = {};
  in.pin_bit_mask = (1ULL << pin::kUsbPower);
  in.mode = GPIO_MODE_INPUT;
  gpio_config(&in);
  in.pin_bit_mask = (1ULL << pin::kButtonAi) | (1ULL << pin::kButtonUp) | (1ULL << pin::kButtonDown);
  in.pull_up_en = GPIO_PULLUP_ENABLE;
  gpio_config(&in);

  esp_err_t err = gpio_install_isr_service(0);
  if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;

  i2c_master_bus_config_t bus = {};
  bus.i2c_port = I2C_NUM_1;
  bus.sda_io_num = pin::kSensorSda;
  bus.scl_io_num = pin::kSensorScl;
  bus.clk_source = I2C_CLK_SRC_DEFAULT;
  bus.glitch_ignore_cnt = 7;
  bus.flags.enable_internal_pullup = 1;
  return i2c_new_master_bus(&bus, &s_sensor_bus);
}

i2c_master_bus_handle_t sensor_bus() { return s_sensor_bus; }
// STICKY_ON_BATTERY (make flash ON_BATTERY=1) behaves as on battery while on USB, so the sleep path can be followed
// in the logs.
#ifdef STICKY_ON_BATTERY
bool usb_powered() { return false; }
#else
bool usb_powered() { return gpio_get_level(pin::kUsbPower) != 0; }
#endif
bool woke_from_deep_sleep() { return s_woke; }

void deep_sleep(uint64_t sleep_us, bool keep_touch_powered, bool touch_wake, int touch_level) {
  // A button still held would wake the chip at once.
  for (int i = 0; i < 300 && any_button_down(); ++i) vTaskDelay(pdMS_TO_TICKS(10));

  hold(pin::kPowerHold, 1);
  hold(pin::kPowerLock, 1);
  hold(pin::kChargeEnable, 0);
  // The panel's controller is in its own deep sleep; keep its rail and lines steady (Seeed's dashboard does too).
  hold(pin::kEpdPower, 1);
  hold(pin::kEpdReset, 1);
  hold(pin::kEpdCs, 1);
  hold(pin::kTouchPower, keep_touch_powered ? 1 : 0);
  hold(pin::kTouchReset, keep_touch_powered ? 1 : 0);
  hold(pin::kMicPower, 0);
  hold(pin::kSdPower, 0);
  hold(pin::kSdCs, 0);
  hold(pin::kBuzzer, 0);
  gpio_deep_sleep_hold_en();

  // Any button wakes the chip; one still down (held, or stuck) would wake it at once, so it is left out.
  uint64_t low_mask = 0;
  for (gpio_num_t b : {pin::kButtonAi, pin::kButtonUp, pin::kButtonDown}) {
    if (gpio_get_level(b) == 0) continue;
    rtc_gpio_pullup_en(b);
    rtc_gpio_pulldown_dis(b);
    low_mask |= 1ULL << b;
  }
  if (touch_wake && keep_touch_powered) {
    // GT911 INT has a 10K pull-up to the touch rail. ext1 has one level for all its pins, so a high-active INT
    // goes on ext0.
    if (touch_level == 0) {
      low_mask |= 1ULL << pin::kTouchInt;
    } else {
      ESP_ERROR_CHECK(esp_sleep_enable_ext0_wakeup(pin::kTouchInt, 1));
    }
  }
  if (low_mask != 0) ESP_ERROR_CHECK(esp_sleep_enable_ext1_wakeup_io(low_mask, ESP_EXT1_WAKEUP_ANY_LOW));
  if (sleep_us > 0) esp_sleep_enable_timer_wakeup(sleep_us);
  ESP_LOGI(kTag, "Deep sleep for %llu s (touch %s)", sleep_us / 1000000ULL,
           keep_touch_powered ? (touch_wake ? "wakes" : "powered") : "off");
  esp_deep_sleep_start();
}

void power_off() {
  ESP_LOGI(kTag, "Power off");
  for (gpio_num_t p : {pin::kPowerHold, pin::kPowerLock}) gpio_hold_dis(p);
  gpio_set_level(pin::kPowerHold, 0);
  gpio_set_level(pin::kPowerLock, 0);
  esp_rom_delay_us(10);
  gpio_set_level(pin::kPowerLock, 1);
  esp_rom_delay_us(10);
  gpio_set_level(pin::kPowerLock, 0);
  vTaskDelay(pdMS_TO_TICKS(250));
  // Still running: USB power keeps the rail on. Re-latch so unplugging doesn't cut it.
  gpio_set_level(pin::kPowerHold, 1);
  gpio_set_level(pin::kPowerLock, 1);
}

}  // namespace board
