// The 3.97" 800x480 e-paper: SSD1677 (v1 boards) or SSD2677 (v2), found at the first boot.
//
// Every refresh is self-contained: the panel is powered, the controller reset, gets the whole frame, refreshes, goes
// to deep sleep and the panel's power goes off. Nothing has to survive in the controller, so a partial refresh works
// after the ESP32 slept, as long as the caller passes the frame the panel shows (re-rendered from saved state).
#pragma once

#include <cstdint>

#include "esp_err.h"

namespace display {

enum class Controller : uint8_t { Unknown, Ssd1677, Ssd2677 };

// Sets up the panel's pins, unpowered. Finds the controller on a cold boot; after deep sleep it is remembered.
esp_err_t init();
Controller controller();
const char *controller_name();

// Waveform temperature in degrees C (the SSD2677 chooses its waveform by it). Default 20.
void set_temperature(float celsius);

// Full refresh in four grey levels. frame: 800x480, 2 bpp (sticky::Canvas format).
esp_err_t show_gray4(const uint8_t *frame);

// Black and white. mono: 800x480, 1 bpp, 1 = white (Canvas::to_mono). With previous (the frame on the panel, same
// format) a partial refresh: no flashing, only changed pixels are driven; without, a full black-and-white refresh.
esp_err_t show_mono(const uint8_t *mono, const uint8_t *previous);

}  // namespace display
