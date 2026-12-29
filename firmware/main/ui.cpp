#include "ui.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "agenda.h"
#include "assets.h"
#include "civil.h"
#include "esp_log.h"
#include "store.h"
#include "weather.h"

namespace ui {
namespace {

using sticky::Align;
using sticky::Canvas;
namespace font = assets::font;
constexpr char kTag[] = "ui";

void image(Canvas &c, const char *name, int x, int y) {
  if (const sticky::Image *img = assets::image(name)) {
    c.blit(*img, x, y);
  } else {
    ESP_LOGW(kTag, "No image %s", name);
  }
}

const char *const kDays[] = {"zo", "ma", "di", "wo", "do", "vr", "za"};
const char *const kMonths[] = {"jan", "feb", "mrt", "apr", "mei", "jun", "jul", "aug", "sep", "okt", "nov", "dec"};

void date_text(const Screen &s, char *out, size_t size) {
  snprintf(out, size, "%s %d %s", kDays[s.weekday % 7], s.day, kMonths[(s.month + 11) % 12]);
}

// Portrait (docs/weer-layout.md): the clock on top, the temperature, the sky icons in a column beside the mascot,
// the clothes along the bottom.
void weer_portrait(const Screen &s, Canvas &c) {
  char text[48];
  date_text(s, text, sizeof text);
  if (s.hour >= 0) {
    char clock[16];
    snprintf(clock, sizeof clock, "%02d:%02d", s.hour, s.minute);
    c.text(font::clock, 240, 124, clock, Align::Center);
    c.text(font::date, 240, 172, text, Align::Center);
  } else if (s.day > 0) {
    c.text(font::black64, 240, 120, text, Align::Center);
  }
  const Weather &w = s.weather;
  if (!w.valid) {
    c.text(font::message, 240, 420, "Geen weerbericht", Align::Center);
    return;
  }
  const auto outfit = sticky::Outfit(w.outfit);
  if (const sticky::Image *img = assets::character(s.character, sticky::outfit_id(outfit))) c.blit(*img, 156, 264);
  snprintf(text, sizeof text, "%d°", w.temperature);
  c.text(font::temperature, 16, 266, text);
  char name[32];
  const struct { uint8_t sky; int y; const char *label; } icons[] = {{w.sky_now, 284, "nu"}, {w.sky_later, 448, "straks"}};
  for (const auto &i : icons) {
    snprintf(name, sizeof name, "weather/%s", sticky::sky_id(sticky::Sky(i.sky)));
    image(c, name, 16, i.y);
    c.text(font::label26, 76, i.y + 146, i.label, Align::Center);
  }
  const int n = w.cloth_count < 1 ? 1 : w.cloth_count > 4 ? 4 : w.cloth_count;
  const int slot = 480 / n;
  for (int i = 0; i < w.cloth_count && i < 4; ++i) {
    const auto cloth = sticky::Cloth(w.clothes[i]);
    const int cx = slot * i + slot / 2;
    snprintf(name, sizeof name, "clothes/%s", sticky::cloth_id(cloth));
    image(c, name, cx - 48, 672);
    c.text(font::label22, cx, 790, sticky::cloth_label(cloth), Align::Center);
  }
}

void weer(const Screen &s, Canvas &c) {
  if (c.portrait()) return weer_portrait(s, c);
  char text[48];
  date_text(s, text, sizeof text);
  if (s.hour >= 0) {
    char clock[16];
    snprintf(clock, sizeof clock, "%02d:%02d", s.hour, s.minute);
    c.text(font::clock, 336, 118, clock);
    c.text(font::date, 336, 166, text);
  } else if (s.day > 0) {
    c.text(font::black64, 336, 90, text);  // a clock that isn't updated would be wrong: the date takes its place
  }
  const Weather &w = s.weather;
  if (!w.valid) {
    c.text(font::message, 336, 290, "Geen weerbericht");
    return;
  }
  const auto outfit = sticky::Outfit(w.outfit);
  if (const sticky::Image *img = assets::character(s.character, sticky::outfit_id(outfit))) c.blit(*img, 8, 72);
  snprintf(text, sizeof text, "%d°", w.temperature);
  c.text(font::temperature, 336, 290, text);
  char name[32];
  const struct { uint8_t sky; int x; const char *label; } icons[] = {{w.sky_now, 548, "nu"}, {w.sky_later, 672, "straks"}};
  for (const auto &i : icons) {
    snprintf(name, sizeof name, "weather/%s", sticky::sky_id(sticky::Sky(i.sky)));
    image(c, name, i.x, 180);
    c.text(font::label26, i.x + 60, 326, i.label, Align::Center);
  }
  const int n = w.cloth_count < 1 ? 1 : w.cloth_count > 4 ? 4 : w.cloth_count;
  const int slot = 456 / n;
  for (int i = 0; i < w.cloth_count && i < 4; ++i) {
    const auto cloth = sticky::Cloth(w.clothes[i]);
    const int cx = 336 + slot * i + slot / 2;
    snprintf(name, sizeof name, "clothes/%s", sticky::cloth_id(cloth));
    image(c, name, cx - 48, 344);
    c.text(font::label22, cx, 464, sticky::cloth_label(cloth), Align::Center);
  }
}

struct Rect { int x, y, w, h; };
// Side by side in landscape; stacked in portrait, the icon left of the label.
constexpr Rect kTiles[kAppCount] = {{16, 40, 246, 400}, {277, 40, 246, 400}, {538, 40, 246, 400}};
constexpr Rect kTilesPortrait[kAppCount] = {{20, 20, 440, 240}, {20, 280, 440, 240}, {20, 540, 440, 240}};

const Rect *tiles(bool portrait) { return portrait ? kTilesPortrait : kTiles; }

void menu(const Screen &s, Canvas &c) {
  static const char *const kIcons[] = {"ui/weer", "ui/agenda", "ui/tekenen"};
  static const char *const kLabels[] = {"Weer", "Agenda", "Tekenen"};
  for (int i = 0; i < kAppCount; ++i) {
    const Rect &t = tiles(c.portrait())[i];
    c.round_rect(t.x, t.y, t.w, t.h, 32, s.selected == i ? 14 : 6, 0, 3);
    if (c.portrait()) {
      image(c, kIcons[i], t.x + 20, t.y + 20);
      c.text(font::black48, t.x + 330, t.y + 138, kLabels[i], Align::Center);
    } else {
      image(c, kIcons[i], t.x + 23, t.y + 60);
      c.text(font::black48, t.x + t.w / 2, t.y + 340, kLabels[i], Align::Center);
    }
  }
}

// One line if it fits 740 px, else the two most balanced lines (docs/weer-layout.md). Portrait: up to three lines of
// 440 px under the 200 px icon.
void message(Canvas &c, const char *text) {
  if (c.portrait()) {
    char storage[160];
    const char *lines[3];
    const int n = Canvas::wrap_text(font::message, text, 440, 3, storage, sizeof storage, lines);
    for (int i = 0; i < n; ++i) c.text(font::message, 240, 420 + 52 * i, lines[i], Align::Center);
    return;
  }
  constexpr int kWidth = 740;
  if (Canvas::text_width(font::message, text) <= kWidth) {
    c.text(font::message, 400, 320, text, Align::Center);
    return;
  }
  char first[128], best[128] = "";
  const char *rest = text;
  int best_width = 1 << 30;
  for (const char *p = strchr(text, ' '); p != nullptr; p = strchr(p + 1, ' ')) {
    const size_t n = size_t(p - text) < sizeof first - 1 ? size_t(p - text) : sizeof first - 1;
    memcpy(first, text, n);
    first[n] = 0;
    const int a = Canvas::text_width(font::message, first), b = Canvas::text_width(font::message, p + 1);
    if ((a > b ? a : b) < best_width) {
      best_width = a > b ? a : b;
      strcpy(best, first);
      rest = p + 1;
    }
  }
  c.text(font::message, 400, 320, best, Align::Center);
  c.text(font::message, 400, 372, rest, Align::Center);
}

// A 200 px icon with a message under it: Tekenen's notes, the Agenda without data.
void note_screen(Canvas &c, const char *icon, const char *text) {
  if (c.portrait()) image(c, icon, 140, 150);
  else image(c, icon, 300, 50);
  message(c, text);
}

// --- Agenda (docs/weer-layout.md) ---

// The week strip: 7 columns between two arrow zones, under the day.
struct Strip { int y, x, column, h; };
constexpr Strip kStrip = {306, 40, 103, 174};
constexpr Strip kStripPortrait = {584, 24, 61, 216};
const Strip &strip(bool portrait) { return portrait ? kStripPortrait : kStrip; }

// The index of today in the agenda's days, or -1 if there is no agenda covering today.
int today_index(const Screen &s, const sticky::Agenda *a) {
  if (a == nullptr || s.day == 0) return -1;
  const int t = int(days_from_civil(s.year, s.month, s.day) - a->start);
  return t >= 0 && t < sticky::kAgendaDays ? t : -1;
}

int clamp_day(int d) { return d < 0 ? 0 : d >= sticky::kAgendaDays ? sticky::kAgendaDays - 1 : d; }

void icon(Canvas &c, const char *folder, sticky::AgendaIcon i, int x, int y) {
  char name[48];
  snprintf(name, sizeof name, "%s/%s", folder, sticky::agenda_icon_id(i));
  image(c, name, x, y);
}

void time_text(const sticky::AgendaEvent &e, char *out, size_t size) {
  snprintf(out, size, "%02d:%02d", e.minute / 60, e.minute % 60);
}

// A filled triangle pointing left (dir -1) or right (+1), its tip at (x, y).
void arrow(Canvas &c, int x, int y, int dir) {
  for (int dy = -24; dy <= 24; ++dy) {
    const int len = 24 - (dy < 0 ? -dy : dy);
    c.fill_rect(dir > 0 ? x - 24 : x + 24 - len, y + dy, len, 1, 0);
  }
}

// One small event: a 48 px icon, the time and the title on one line, in a w x 66 cell.
void small_event(Canvas &c, const sticky::AgendaEvent &e, int x, int y, int w) {
  char line[64], t[8];
  icon(c, "agenda_klein", e.icon, x, y + 9);
  int tx = x + 60;
  if (e.minute >= 0) {
    time_text(e, t, sizeof t);
    tx += c.text(font::label22, tx, y + 42, t) + 10;
  }
  Canvas::fit_text(font::bold28, e.title, x + w - tx, line, sizeof line);
  c.text(font::bold28, tx, y + 44, line);
}

void agenda_events(const sticky::AgendaDay &d, Canvas &c) {
  char line[64], t[8];
  if (d.count == 0) {
    c.text(font::message, 400, 214, "Niks op de agenda", Align::Center);
    return;
  }
  if (d.count <= 2) {  // one row each, the full width
    for (int i = 0; i < d.count; ++i) {
      const sticky::AgendaEvent &e = d.events[i];
      const int y = 96 + 100 * i;
      icon(c, "agenda", e.icon, 24, y);
      int x = 136;
      if (e.minute >= 0) {
        time_text(e, t, sizeof t);
        x += c.text(font::date, x, y + 62, t) + 16;
      }
      Canvas::fit_text(font::message, e.title, 776 - x, line, sizeof line);
      c.text(font::message, x, y + 62, line);
    }
    return;
  }
  if (d.count > 4) {  // two columns of three small rows
    for (int i = 0; i < d.count; ++i) small_event(c, d.events[i], 24 + 388 * (i % 2), 94 + 66 * (i / 2), 372);
    return;
  }
  for (int i = 0; i < d.count; ++i) {  // a 2x2 grid
    const sticky::AgendaEvent &e = d.events[i];
    const int x = 24 + 388 * (i % 2), y = 96 + 100 * (i / 2);
    icon(c, "agenda", e.icon, x, y);
    int base = y + 42;
    if (e.minute >= 0) {
      time_text(e, t, sizeof t);
      c.text(font::label22, x + 108, y + 26, t);
      base = y + 56;
    }
    char storage[sizeof e.title + 4];
    const char *lines[2];
    const int n = Canvas::wrap_text(font::bold28, e.title, 256, 2, storage, sizeof storage, lines);
    for (int k = 0; k < n; ++k) c.text(font::bold28, x + 108, base + 32 * k, lines[k]);
  }
}

// Portrait: a list down the screen, big rows for up to four events, small ones for more.
void agenda_events_portrait(const sticky::AgendaDay &d, Canvas &c) {
  char t[8];
  if (d.count == 0) {
    c.text(font::message, 240, 340, "Niks op de agenda", Align::Center);
    return;
  }
  if (d.count > 4) {
    for (int i = 0; i < d.count; ++i) small_event(c, d.events[i], 16, 140 + 72 * i, 448);
    return;
  }
  for (int i = 0; i < d.count; ++i) {
    const sticky::AgendaEvent &e = d.events[i];
    const int y = 140 + 108 * i;
    icon(c, "agenda", e.icon, 16, y);
    int base = y + 60;
    if (e.minute >= 0) {
      time_text(e, t, sizeof t);
      c.text(font::label22, 128, y + 26, t);
      base = y + 66;
    }
    // Big on one line when it fits, else two lines a size smaller.
    if (Canvas::text_width(font::message, e.title) <= 336) {
      c.text(font::message, 128, base, e.title);
      continue;
    }
    char storage[sizeof e.title + 4];
    const char *lines[2];
    const int n = Canvas::wrap_text(font::bold28, e.title, 336, 2, storage, sizeof storage, lines);
    const int first = n == 1 ? base - 6 : base - 20;
    for (int k = 0; k < n; ++k) c.text(font::bold28, 128, first + 32 * k, lines[k]);
  }
}

void week_strip(const Screen &s, Canvas &c, const sticky::Agenda *a, int today, int shown) {
  const bool portrait = c.portrait();
  const Strip &st = strip(portrait);
  const int week = shown / 7;
  // Portrait columns hold one icon a row, landscape two.
  const int per_row = portrait ? 1 : 2, rows = portrait ? 3 : 2, room = per_row * rows;
  char text[16];
  int y, m, d;
  for (int i = 0; i < 7; ++i) {
    const int index = week * 7 + i, x = st.x + st.column * i, cx = x + st.column / 2;
    if (index == shown) c.round_rect(x + 2, st.y, st.column - 4, st.h - 4, 12, 4, 0, 3);
    civil_from_days(a->start + index, y, m, d);
    const uint8_t ink = index == today ? 3 : index < today ? 1 : 0;
    const char *weekday = kDays[weekday_from_days(a->start + index)];
    int icons_y = st.y + 46;
    if (portrait) {  // "di" over "29": the narrow column has no room for both on a line
      if (index == today) c.fill_rect(x + 6, st.y + 6, st.column - 12, 56, 0);
      c.text(font::label22, cx, st.y + 28, weekday, Align::Center, ink);
      snprintf(text, sizeof text, "%d", d);
      c.text(font::bold28, cx, st.y + 56, text, Align::Center, ink);
      icons_y = st.y + 66;
    } else {
      if (index == today) c.fill_rect(x + 10, st.y + 8, st.column - 20, 30, 0);
      snprintf(text, sizeof text, "%s %d", weekday, d);
      c.text(font::label22, cx, st.y + 31, text, Align::Center, ink);
    }
    const sticky::AgendaDay &day = a->days[index];
    // As many icons as fit; when more, the last place says how many more.
    const int shown_icons = day.count <= room ? day.count : room - 1;
    for (int k = 0; k < shown_icons; ++k) {
      const bool alone = k % 2 == 0 && k + 1 == day.count;  // the last of an odd count: centred in its row
      const int ix = per_row == 1 || alone ? cx - 24 : cx - 50 + 52 * (k % 2);
      icon(c, "agenda_klein", day.events[k].icon, ix, icons_y + 50 * (k / per_row));
    }
    if (shown_icons < day.count) {
      snprintf(text, sizeof text, "+%d", day.count - shown_icons);
      const int k = shown_icons;
      const int tx = per_row == 1 ? cx : cx - 26 + 52 * (k % 2);
      c.text(font::bold28, tx, icons_y + 50 * (k / per_row) + 36, text, Align::Center);
    }
  }
  if (week == 0) arrow(c, c.width() - 4 - (portrait ? 0 : 4), st.y + st.h / 2, 1);
  else arrow(c, portrait ? 2 : 8, st.y + st.h / 2, -1);
}

void agenda(const Screen &s, Canvas &c) {
  static const char *const kDayNames[] = {"Zondag", "Maandag", "Dinsdag", "Woensdag", "Donderdag", "Vrijdag", "Zaterdag"};
  const sticky::Agenda *a = store::agenda();
  const int today = today_index(s, a);
  if (today < 0) {
    note_screen(c, "ui/agenda", "Nog geen agenda");
    return;
  }
  const bool portrait = c.portrait();
  const int shown = clamp_day(today + s.agenda_day);
  char text[32];
  int y, m, d;
  const int32_t shown_days = a->start + shown;
  civil_from_days(shown_days, y, m, d);
  const char *title = shown == today ? "Vandaag" : shown == today + 1 ? "Morgen" : shown == today - 1 ? "Gisteren"
                                                                                                    : kDayNames[weekday_from_days(shown_days)];
  snprintf(text, sizeof text, "%s %d %s", kDays[weekday_from_days(shown_days)], d, kMonths[m - 1]);
  if (portrait) {
    c.text(font::black64, 16, 70, title);
    c.text(font::date, 16, 118, text);
    agenda_events_portrait(a->days[shown], c);
  } else {
    c.text(font::black64, 24, 72, title);
    c.text(font::date, 776, 68, text, Align::Right);
    agenda_events(a->days[shown], c);
  }
  c.fill_rect(0, strip(portrait).y - 8, c.width(), 3, 0);
  week_strip(s, c, a, today, shown);
}

void tekenen(const Screen &s, Canvas &c) {
  struct NoteText { const char *icon, *text; };
  static const NoteText kNotes[] = {
      {nullptr, nullptr},
      {"ui/microfoon", "Houd de knop ingedrukt en vertel wat ik moet tekenen"},
      {"ui/microfoon", "Ik luister…"},
      {"ui/potlood", "Ik ben aan het tekenen…"},
      {"ui/niet_verstaan", "Ik verstond je niet, probeer het nog eens"},
      {"ui/mag_niet", "Dat mag ik niet tekenen, probeer iets anders"},
      {"ui/niet_verstaan", "Het lukte niet, probeer het nog eens"},
      {"ui/geen_verbinding", "Tekenen werkt alleen thuis"},
      {"ui/potlood", "Even wachten, ik ben nog bezig met andere tekeningen"},
  };
  store::Entry e;
  if (c.portrait() && s.note == Note::None && store::entry(s.drawing, e)) {
    // A landscape drawing in portrait: scaled to the width, the prompt under it.
    static uint8_t *const frame = static_cast<uint8_t *>(malloc(Canvas::kBytes));  // PSRAM
    if (frame != nullptr && store::load(s.drawing, frame)) {
      char counter[16];
      snprintf(counter, sizeof counter, "%d/%d", s.drawing + 1, store::count());
      c.round_rect(376, 16, 88, 40, 10, 3, 0, 3);
      c.text(font::bold28, 420, 46, counter, Align::Center);
      c.draw_frame(frame, 0, 196, 480, 288);
      char storage[sizeof e.prompt + 8];
      const char *lines[3];
      const int n = Canvas::wrap_text(font::date, e.prompt, 440, 3, storage, sizeof storage, lines);
      for (int i = 0; i < n; ++i) c.text(font::date, 240, 560 + 46 * i, lines[i], Align::Center);
      return;
    }
  }
  if (!c.portrait() && s.note == Note::None && store::entry(s.drawing, e) && store::load(s.drawing, c.data())) {
    char counter[16];
    snprintf(counter, sizeof counter, "%d/%d", s.drawing + 1, store::count());
    c.round_rect(704, 8, 88, 40, 10, 3, 0, 3);
    c.text(font::bold28, 748, 38, counter, Align::Center);
    if (e.prompt[0] != 0) {
      char line[sizeof e.prompt + 4];
      Canvas::fit_text(font::bold28, e.prompt, 780, line, sizeof line);
      c.fill_rect(0, 436, 800, 44, 3);
      c.fill_rect(0, 436, 800, 3, 0);
      c.text(font::bold28, 400, 470, line, Align::Center);
    }
    return;
  }
  const NoteText &n = kNotes[int(s.note == Note::None ? Note::Intro : s.note)];
  note_screen(c, n.icon, n.text);
}

}  // namespace

bool Screen::operator==(const Screen &o) const { return memcmp(this, &o, sizeof *this) == 0; }

void render(const Screen &s, Canvas &c) {
  c.set_rotation(s.rotation);
  c.clear();
  switch (s.view) {
    case View::Weer: weer(s, c); break;
    case View::Menu: menu(s, c); break;
    case View::Agenda: agenda(s, c); break;
    case View::Tekenen: tekenen(s, c); break;
  }
}

int menu_tile_at(const Screen &s, int x, int y) {
  for (int i = 0; i < kAppCount; ++i) {
    const Rect &t = tiles(s.rotation & 1)[i];
    if (x >= t.x && x < t.x + t.w && y >= t.y && y < t.y + t.h) return i;
  }
  return -1;
}

bool agenda_tap(Screen &s, int x, int y) {
  const int today = today_index(s, store::agenda());
  const Strip &st = strip(s.rotation & 1);
  if (today < 0 || y < st.y - 8) return false;
  const int shown = clamp_day(today + s.agenda_day), week = shown / 7;
  int day;
  if (x < st.x) day = shown - 7;
  else if (x >= st.x + 7 * st.column) day = shown + 7;
  else day = week * 7 + (x - st.x) / st.column;
  s.agenda_day = int8_t(clamp_day(day) - today);
  return true;
}

void agenda_step(Screen &s, int days) {
  const int today = today_index(s, store::agenda());
  if (today >= 0) s.agenda_day = int8_t(clamp_day(today + s.agenda_day + days) - today);
}

}  // namespace ui
