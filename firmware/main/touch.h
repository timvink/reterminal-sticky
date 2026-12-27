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

}  // namespace touch
