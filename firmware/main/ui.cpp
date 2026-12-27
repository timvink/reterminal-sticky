#include "ui.h"

#include <cstdio>
#include <cstring>

#include "assets.h"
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

void date_text(const Screen &s, char *out, size_t size) {
  static const char *const kDays[] = {"zo", "ma", "di", "wo", "do", "vr", "za"};
  static const char *const kMonths[] = {"jan", "feb", "mrt", "apr", "mei", "jun",
                                        "jul", "aug", "sep", "okt", "nov", "dec"};
  snprintf(out, size, "%s %d %s", kDays[s.weekday % 7], s.day, kMonths[(s.month + 11) % 12]);
}

void weer(const Screen &s, Canvas &c) {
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

constexpr struct { int x, y, w, h; } kTiles[] = {{40, 40, 340, 400}, {420, 40, 340, 400}};

void menu(const Screen &s, Canvas &c) {
  static const char *const kIcons[] = {"ui/weer", "ui/tekenen"};
  static const char *const kLabels[] = {"Weer", "Tekenen"};
  for (int i = 0; i < 2; ++i) {
    const auto &t = kTiles[i];
    c.round_rect(t.x, t.y, t.w, t.h, 32, s.selected == i ? 14 : 6, 0, 3);
    image(c, kIcons[i], t.x + 70, t.y + 60);
    c.text(font::black64, t.x + t.w / 2, t.y + 340, kLabels[i], Align::Center);
  }
}

// One line if it fits 740 px, else the two most balanced lines (docs/weer-layout.md).
void message(Canvas &c, const char *text) {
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
  if (s.note == Note::None && store::entry(s.drawing, e) && store::load(s.drawing, c.data())) {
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
  // ui/mag_niet is still to be drawn; until then the pencil.
  image(c, assets::image(n.icon) != nullptr ? n.icon : "ui/potlood", 300, 50);
  message(c, n.text);
}

}  // namespace

bool Screen::operator==(const Screen &o) const { return memcmp(this, &o, sizeof *this) == 0; }

void render(const Screen &s, Canvas &c) {
  c.clear();
  switch (s.view) {
    case View::Weer: weer(s, c); break;
    case View::Menu: menu(s, c); break;
    case View::Tekenen: tekenen(s, c); break;
  }
}

int menu_tile_at(int x, int y) {
  for (int i = 0; i < 2; ++i) {
    const auto &t = kTiles[i];
    if (x >= t.x && x < t.x + t.w && y >= t.y && y < t.y + t.h) return i;
  }
  return -1;
}

}  // namespace ui
