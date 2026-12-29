// Which way up the Sticky hangs, from the accelerometer. Pure C++: host-tested in firmware/test.
#pragma once

#include <cstdint>

namespace sticky {

// Quarter turns clockwise (seen from the front) from upright landscape, the grey AI button on top: 0 ... 3
// (ui::Screen::rotation). Gravity is the accelerometer reading in g along its own x, y and z axes.
// Keeps `current` unless the Sticky clearly hangs another way: lying flat, or tilted near a diagonal, changes
// nothing, so it doesn't flip back and forth.
uint8_t rotation_from_gravity(float x, float y, float z, uint8_t current);

}  // namespace sticky
