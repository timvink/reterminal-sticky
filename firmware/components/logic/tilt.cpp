#include "tilt.h"

#include <cmath>

namespace sticky {

namespace {

// Where the accelerometer's axes point on this board, checked on the device (2026-12-29): the rotation at which gravity pulls
// along -x, +x, -y and +y.
constexpr uint8_t kRotationFor[4] = {2, 0, 3, 1};

}  // namespace

uint8_t rotation_from_gravity(float x, float y, float z, uint8_t current) {
  const float in_plane = std::sqrt(x * x + y * y);
  // Flat on a table (most of g along z) says nothing about which way is up.
  if (in_plane < 0.5f || in_plane < std::fabs(z)) return current;
  // Within 25 degrees of an axis, so a Sticky hanging a little crooked or held at about 45 degrees keeps its layout.
  const float limit = std::cos(25.0f * float(M_PI) / 180.0f) * in_plane;
  if (std::fabs(x) >= limit) return kRotationFor[x < 0 ? 0 : 1];
  if (std::fabs(y) >= limit) return kRotationFor[y < 0 ? 2 : 3];
  return current;
}

}  // namespace sticky
