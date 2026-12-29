// Images from assets/ and the Nunito fonts, converted at build time by firmware/gen/assets.py.
#pragma once

#include "gfx.h"

namespace assets {

struct NamedImage {
  const char *name;  // path under assets/ without ".png", e.g. "weather/zon"
  sticky::Image image;
};
extern const NamedImage kImages[];
extern const int kImageCount;

// The folders under assets/pokemon/, sorted: the daily rotation.
extern const char *const kCharacters[];
extern const int kCharacterCount;

// nullptr if there is no such image.
const sticky::Image *image(const char *name);
// The character's picture for an outfit: <character>/<outfit>, else <character>/default.
const sticky::Image *character(int index, const char *outfit_id);

namespace font {
extern const sticky::Font clock, temperature, black64, black48, message, date, bold28, label26, label22;
}

}  // namespace assets
