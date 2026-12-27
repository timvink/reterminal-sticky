// The screens (docs/weer-layout.md), drawn from a small state that survives deep sleep, so the frame the panel shows
// can be drawn again for a partial refresh.
#pragma once

#include <cstdint>

#include "gfx.h"

namespace ui {

enum class View : uint8_t { Weer, Menu, Tekenen };

// What Tekenen shows instead of a drawing. Intro: the microphone screen it opens on.
enum class Note : uint8_t { None, Intro, Listening, Working, NotUnderstood, Refused, Failed, Offline, Busy };

struct Weather {
  bool valid;
  int8_t temperature;  // rounded, degrees C
  uint8_t sky_now, sky_later;  // sticky::Sky
  uint8_t outfit;              // sticky::Outfit
  uint8_t cloth_count;
  uint8_t clothes[4];  // sticky::Cloth
};

struct Screen {
  View view;
  // Weer
  Weather weather;
  uint8_t character;  // index into assets::kCharacters
  int16_t year;
  uint8_t month, day, weekday;  // 1-12, 1-31 (0: date unknown, not shown), 0 = Sunday
  int8_t hour, minute;          // hour < 0: the clock is hidden
  // Menu
  uint8_t selected;  // 0 Weer, 1 Tekenen
  // Tekenen
  Note note;
  uint8_t drawing;  // 0 = newest

  bool operator==(const Screen &o) const;
};

void render(const Screen &s, sticky::Canvas &c);

// The menu tile at a touch point, or -1.
int menu_tile_at(int x, int y);

}  // namespace ui
