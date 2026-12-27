// How the 800x480 canvas maps onto the panel's native rows (display.cpp) and the touch panel onto the canvas
// (touch.cpp). Seeed's examples show the image rotated 180 degrees from ESPHome's seeed-reterminal-sticky model;
// this is ESPHome's, which the ESPHome firmware showed upright on this device.
#pragma once

namespace orientation {
constexpr bool kRotate180 = false;  // true: Seeed's orientation
constexpr bool kFlipX = !kRotate180;
constexpr bool kFlipY = kRotate180;
}  // namespace orientation
