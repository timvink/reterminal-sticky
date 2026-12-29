// Renders the firmware's screens on the Mac (make preview): the same ui.cpp, fonts and images as on the device,
// written as BMP files in grey (full refresh) and dithered black and white (partial refresh).
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "agenda.h"
#include "civil.h"
#include "gfx.h"
#include "store.h"
#include "ui.h"
#include "weather.h"

namespace store {  // one fake drawing: a grey ramp with circles
int count() { return 3; }
bool entry(int i, Entry &out) {
  snprintf(out.id, sizeof out.id, "20261227-150000-000%d", i);
  strcpy(out.prompt, "Een olifant met een paraplu die over een regenboog loopt in de zon");
  return i < 3;
}
bool load(int, uint8_t *frame) {
  sticky::Canvas c(frame);
  c.clear();
  for (int y = 0; y < 480; ++y)
    for (int x = 0; x < 800; ++x) {
      const int dx = x - 400, dy = y - 240;
      if ((dx * dx + dy * dy) / 3000 % 2 == 0) c.set(x, y, uint8_t(x / 200));
    }
  return true;
}
// The agenda from Monday 28 December 2026, as the homelab would send it.
sticky::Agenda s_agenda;
bool s_has_agenda = true;
const sticky::Agenda *agenda() { return s_has_agenda ? &s_agenda : nullptr; }
}  // namespace store

namespace {

void add_event(int day, const char *title, sticky::AgendaIcon icon, int minute = -1) {
  sticky::AgendaDay &d = store::s_agenda.days[day];
  sticky::AgendaEvent &e = d.events[d.count++];
  snprintf(e.title, sizeof e.title, "%s", title);
  e.icon = icon;
  e.minute = int16_t(minute);
}

void fake_agenda() {
  using I = sticky::AgendaIcon;
  store::s_agenda.start = int32_t(days_from_civil(2026, 12, 28));
  for (int i = 0; i < 7; ++i) add_event(i, "Kerstvakantie", I::Vakantie);
  add_event(3, "Oudejaarsavond", I::OudEnNieuw);
  add_event(4, "Nieuwjaarsdag", I::OudEnNieuw);
  add_event(1, "Logeren bij opa en oma", I::Logeren);
  add_event(1, "Tandarts", I::Dokter, 14 * 60 + 15);
  add_event(1, "Voetbal Noam", I::Voetbal, 18 * 60 + 30);
  for (int w = 7; w < 14; w += 7) {
    add_event(w + 1, "Noam gym", I::Gym);
    add_event(w + 1, "Adam gym", I::Gym);
    add_event(w + 2, "Adam gym", I::Gym);
    add_event(w + 3, "Noam gym", I::Gym);
  }
  add_event(9, "Zwemles Adam", I::Zwemmen, 16 * 60);
  // A busy day: six, the most a day holds.
  add_event(2, "Oma jarig", I::Verjaardag);
  add_event(2, "Noam naar de dokter", I::Dokter, 9 * 60);
  add_event(2, "Pianoles Adam", I::Muziek, 13 * 60 + 30);
  add_event(2, "Zwemmen", I::Zwemmen, 15 * 60);
  add_event(2, "Etentje bij de buren", I::Uitje, 18 * 60);
}


// Upright for the viewer: the panel's pixels turned back by the screen's rotation (sticky::Canvas).
void write_bmp(const std::string &path, const uint8_t *frame, bool mono, int rotation) {
  std::vector<uint8_t> panel(800 * 480);
  std::vector<uint8_t> &grey = panel;
  if (mono) {
    std::vector<uint8_t> m(sticky::Canvas::kMonoBytes);
    sticky::Canvas(const_cast<uint8_t *>(frame)).to_mono(m.data());
    for (int i = 0; i < 800 * 480; ++i) grey[i] = (m[i / 8] >> (7 - i % 8) & 1) ? 255 : 0;
  } else {
    for (int i = 0; i < 800 * 480; ++i) grey[i] = uint8_t((frame[i / 4] >> (6 - 2 * (i % 4)) & 3) * 85);
  }
  const bool portrait = rotation & 1;
  const int w = portrait ? 480 : 800, h = portrait ? 800 : 480;
  auto at = [&](int x, int y) {  // the viewer's (x, y) on the panel, as Canvas::to_panel
    switch (rotation & 3) {
      case 1: return panel[size_t(479 - x) * 800 + size_t(y)];
      case 2: return panel[size_t(479 - y) * 800 + size_t(799 - x)];
      case 3: return panel[size_t(x) * 800 + size_t(799 - y)];
      default: return panel[size_t(y) * 800 + size_t(x)];
    }
  };
  FILE *f = fopen(path.c_str(), "wb");
  const uint32_t data = uint32_t(w * h * 3), size = 54 + data;
  const uint8_t header[54] = {'B', 'M', uint8_t(size), uint8_t(size >> 8), uint8_t(size >> 16), uint8_t(size >> 24),
                              0, 0, 0, 0, 54, 0, 0, 0, 40, 0, 0, 0, uint8_t(w), uint8_t(w >> 8), 0, 0, uint8_t(h),
                              uint8_t(h >> 8), 0, 0, 1, 0, 24, 0};
  fwrite(header, 1, 54, f);
  for (int y = h - 1; y >= 0; --y)
    for (int x = 0; x < w; ++x) {
      const uint8_t v = at(x, y);
      const uint8_t px[3] = {v, v, v};
      fwrite(px, 1, 3, f);
    }
  fclose(f);
}

ui::Weather weather(float temp, float feels, int code, int later_code, int prob, float mm, float snow) {
  sticky::Weather w = {};
  w.time = 1798380000;
  w.temperature_c = temp;
  w.feels_like_c = feels;
  w.weather_code = code;
  w.hour_count = 7;
  for (int i = 0; i < 7; ++i)
    w.hours[i] = {w.time - 1800 + i * 3600, feels, i ? mm : 0, i ? prob : 0, snow, i ? later_code : code};
  const sticky::Advice a = sticky::advise(w);
  ui::Weather u = {};
  u.valid = true;
  u.temperature = int8_t(temp < 0 ? temp - 0.5f : temp + 0.5f);
  u.sky_now = uint8_t(sticky::sky_now(w));
  u.sky_later = uint8_t(sticky::sky_later(w, 3600));
  u.outfit = uint8_t(a.outfit);
  u.cloth_count = a.cloth_count;
  for (int i = 0; i < a.cloth_count; ++i) u.clothes[i] = uint8_t(a.clothes[i]);
  return u;
}

}  // namespace

int main(int argc, char **argv) {
  const std::string out = argc > 1 ? argv[1] : ".";
  static uint8_t frame[sticky::Canvas::kBytes];
  sticky::Canvas c(frame);
  struct Shot { const char *name; ui::Screen s; };
  std::vector<Shot> shots;
  std::vector<std::string> names;  // of the portrait shots
  ui::Screen base = {};
  base.year = 2026; base.month = 12; base.day = 28; base.weekday = 1; base.hour = 7; base.minute = 42;
  const struct { const char *name; ui::Weather w; int character; } weers[] = {
      {"weer-jas", weather(8, 4.8f, 3, 61, 60, 0.4f, 0), 0},
      {"weer-zomer", weather(24, 25, 0, 2, 0, 0, 0), 1},
      {"weer-koude-regen", weather(3, -0.5f, 63, 65, 90, 3.0f, 0), 2},
      {"weer-sneeuw", weather(-12, -16, 73, 75, 80, 1, 1.2f), 3},
      {"weer-trui", weather(19, 18, 2, 95, 30, 0, 0), 4},
      {"weer-dunne-jas", weather(14, 13, 45, 1, 0, 0, 0), 5},
  };
  for (const auto &w : weers) {
    ui::Screen s = base;
    s.weather = w.w;
    s.character = uint8_t(w.character);
    shots.push_back({w.name, s});
  }
  ui::Screen hidden = shots[0].s;
  hidden.hour = -1;
  shots.push_back({"weer-zonder-klok", hidden});
  ui::Screen none = base;
  shots.push_back({"weer-geen-weer", none});
  const char *menus[] = {"menu-weer", "menu-agenda", "menu-tekenen"};
  for (int i = 0; i < ui::kAppCount; ++i) {
    ui::Screen s = base;
    s.view = ui::View::Menu;
    s.selected = uint8_t(i);
    shots.push_back({menus[i], s});
  }
  fake_agenda();
  const struct { const char *name; int day; int offset; } agendas[] = {
      {"agenda-vandaag", 28, 0},        // Monday: one event
      {"agenda-vol", 29, 0},            // Tuesday: four
      {"agenda-morgen", 28, 1},
      {"agenda-volgende-week", 29, 8},  // Wednesday next week
      {"agenda-leeg", 29, 12},          // nothing on that day
      {"agenda-druk", 29, 1},           // six
  };
  for (const auto &a : agendas) {
    ui::Screen s = base;
    s.view = ui::View::Agenda;
    s.day = uint8_t(a.day);
    s.hour = -1;
    s.agenda_day = int8_t(a.offset);
    shots.push_back({a.name, s});
  }
  const char *notes[] = {nullptr, "tekenen-leeg", "tekenen-luistert", "tekenen-bezig", "tekenen-niet-verstaan",
                         "tekenen-geweigerd", "tekenen-mislukt", "tekenen-geen-verbinding", "tekenen-druk"};
  for (int i = 0; i < 9; ++i) {
    ui::Screen s = base;
    s.view = ui::View::Tekenen;
    s.note = ui::Note(i);
    s.drawing = 1;
    shots.push_back({i ? notes[i] : "tekenen-tekening", s});
  }
  ui::Screen nothing = base;
  nothing.view = ui::View::Agenda;
  shots.push_back({"agenda-geen", nothing});
  // Every screen again in portrait (turned a quarter clockwise), and a few the other way round.
  const size_t landscape = shots.size();
  for (size_t i = 0; i < landscape; ++i) {
    Shot p = shots[i];
    p.s.rotation = 1;
    shots.push_back({nullptr, p.s});
    names.push_back(std::string(shots[i].name) + "-staand");
  }
  for (size_t i : {size_t(0), size_t(9)}) {
    Shot p = shots[i];
    p.s.rotation = 3;
    shots.push_back({nullptr, p.s});
    names.push_back(std::string(shots[i].name) + "-staand-andersom");
  }
  for (size_t i = 0; i < shots.size(); ++i) {
    const std::string name = i < landscape ? shots[i].name : names[i - landscape];
    store::s_has_agenda = name.rfind("agenda-geen", 0) != 0;
    ui::render(shots[i].s, c);
    write_bmp(out + "/" + name + ".bmp", frame, false, shots[i].s.rotation);
    write_bmp(out + "/" + name + "-bw.bmp", frame, true, shots[i].s.rotation);
  }
  printf("%zu screens in %s\n", shots.size(), out.c_str());
}
