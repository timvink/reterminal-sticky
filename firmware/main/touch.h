// GT911 capacitive touch on its own I2C bus and switched 3.3 V rail.
#pragma once

#include "esp_err.h"

namespace touch {

// Powers the controller, resets it and reads its configuration.
esp_err_t init();
// Switches the rail off.
void power_off();

// Polls the controller. True once when a touch ends, with where it started, in canvas coordinates.
bool poll_tap(int &x, int &y);

// The INT pin's active level from the controller's configuration (0x804D): 0 = low/falling, 1 = high/rising.
int int_active_level();

// Clears any pending report and waits (up to 2 s) until INT has been idle for 100 ms, so it can wake the chip.
bool wait_idle();

// GT911 gesture mode: low power, INT fires on a gesture such as a double tap (for the power spike).
bool enter_gesture_mode();

}  // namespace touch
