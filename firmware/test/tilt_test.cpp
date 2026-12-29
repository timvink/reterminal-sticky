#include "check.h"
#include "tilt.h"

using sticky::rotation_from_gravity;

TEST(tilt_picks_the_axis_gravity_pulls_along) {
  // The four ways it can hang: each gives a different rotation, and all four are covered.
  const uint8_t a = rotation_from_gravity(-1, 0, 0, 9), b = rotation_from_gravity(1, 0, 0, 9);
  const uint8_t c = rotation_from_gravity(0, -1, 0, 9), d = rotation_from_gravity(0, 1, 0, 9);
  CHECK_EQ(a + b + c + d, 6);
  CHECK(a != b && c != d && a != c && a != d && b != c && b != d);
  CHECK_EQ(a % 2, b % 2);  // opposite ways up are both landscape or both portrait
}

TEST(tilt_keeps_the_layout_when_unclear) {
  CHECK_EQ(rotation_from_gravity(0.05f, 0.1f, 1.0f, 3), 3);   // flat on a table
  CHECK_EQ(rotation_from_gravity(0.7f, 0.7f, 0.1f, 2), 2);    // on a corner
  CHECK_EQ(rotation_from_gravity(0.3f, 0.2f, 0.9f, 1), 1);    // leaning back a lot
  CHECK_EQ(rotation_from_gravity(-0.95f, 0.3f, 0.1f, 1), rotation_from_gravity(-1, 0, 0, 1));  // a bit crooked
}
