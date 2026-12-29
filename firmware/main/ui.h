// The screens (docs/weer-layout.md), drawn from a small state that survives deep sleep, so the frame the panel shows
// can be drawn again for a partial refresh.
#pragma once

#include <cstdint>

#include "gfx.h"

namespace ui {

// The apps, in menu order, then the menu.
enum class View : uint8_t { Weer, Agenda, Tekenen, Menu };
constexpr int kAppCount = 3;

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
  uint8_t rotation;  // quarter turns clockwise from upright landscape (sticky::Canvas): 1 and 3 are portrait
  // Weer
  Weather weather;
  uint8_t character;  // index into assets::kCharacters
  int16_t year;
  uint8_t month, day, weekday;  // 1-12, 1-31 (0: date unknown, not shown), 0 = Sunday
  int8_t hour, minute;          // hour < 0: the clock is hidden
  // Menu
  uint8_t selected;  // the tile: a View below kAppCount
  // Agenda (also uses the date above)
  int8_t agenda_day;      // the day shown, relative to today
  uint32_t agenda_stamp;  // changes with the agenda's content, so new data gets a full refresh
  // Tekenen
  Note note;
  uint8_t drawing;  // 0 = newest

  bool operator==(const Screen &o) const;
};

void render(const Screen &s, sticky::Canvas &c);

// Touch points are in the viewer's coordinates for s.rotation (sticky::from_panel).
// The menu tile at a touch point, or -1.
int menu_tile_at(const Screen &s, int x, int y);

// Agenda: a tap on the week strip picks a day or the other week; returns false for a tap elsewhere.
bool agenda_tap(Screen &s, int x, int y);
// Agenda: the day before (-1) or after (+1), within the agenda's two weeks.
void agenda_step(Screen &s, int days);

}  // namespace ui
