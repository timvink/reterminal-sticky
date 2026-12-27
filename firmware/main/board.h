// The reTerminal Sticky's pins, power latch and shared I2C bus (pin map from Seeed's pin_config.h, docs/connecting.md).
#pragma once

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_err.h"

namespace pin {
constexpr gpio_num_t kButtonAi = GPIO_NUM_4;  // also powers the board on; all buttons active low
constexpr gpio_num_t kButtonUp = GPIO_NUM_5;
constexpr gpio_num_t kButtonDown = GPIO_NUM_6;
constexpr gpio_num_t kPowerHold = GPIO_NUM_45;  // D of the 74AHC1G79 power latch
constexpr gpio_num_t kPowerLock = GPIO_NUM_46;  // its clock
constexpr gpio_num_t kUsbPower = GPIO_NUM_9;    // high while USB (external) power is present
constexpr gpio_num_t kChargeEnable = GPIO_NUM_39;  // active low
constexpr gpio_num_t kSensorScl = GPIO_NUM_0;   // I2C1: SHT40, IMU, PCF8563, BQ27220
constexpr gpio_num_t kSensorSda = GPIO_NUM_1;
constexpr gpio_num_t kTouchScl = GPIO_NUM_2;    // I2C0: GT911
constexpr gpio_num_t kTouchSda = GPIO_NUM_3;
constexpr gpio_num_t kTouchInt = GPIO_NUM_21;
constexpr gpio_num_t kTouchReset = GPIO_NUM_41;
constexpr gpio_num_t kTouchPower = GPIO_NUM_42;
constexpr gpio_num_t kEpdMiso = GPIO_NUM_12;
constexpr gpio_num_t kEpdClk = GPIO_NUM_13;
constexpr gpio_num_t kEpdMosi = GPIO_NUM_14;
constexpr gpio_num_t kEpdCs = GPIO_NUM_15;
constexpr gpio_num_t kEpdDc = GPIO_NUM_16;
constexpr gpio_num_t kEpdReset = GPIO_NUM_17;
constexpr gpio_num_t kEpdBusy = GPIO_NUM_18;
constexpr gpio_num_t kEpdPower = GPIO_NUM_47;
constexpr gpio_num_t kMicClk = GPIO_NUM_19;
constexpr gpio_num_t kMicData = GPIO_NUM_20;
constexpr gpio_num_t kMicPower = GPIO_NUM_38;
constexpr gpio_num_t kSdCs = GPIO_NUM_8;
constexpr gpio_num_t kSdPower = GPIO_NUM_10;
constexpr gpio_num_t kBuzzer = GPIO_NUM_48;
}  // namespace pin

namespace board {

// Latches the power, releases the pins held through deep sleep, sets the idle state of the peripherals' power
// switches and creates the sensor I2C bus.
esp_err_t init();
i2c_master_bus_handle_t sensor_bus();
bool usb_powered();
bool woke_from_deep_sleep();

// Holds the power latch and peripheral rails through deep sleep (touch rail as given) and enters it.
// Wakes on any button, on the timer if sleep_us > 0, and on touch if touch_wake (GT911 INT at touch_level).
[[noreturn]] void deep_sleep(uint64_t sleep_us, bool keep_touch_powered, bool touch_wake, int touch_level);

// Releases the power latch: the board switches off unless USB power is present.
void power_off();

}  // namespace board
