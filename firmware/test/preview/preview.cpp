// Renders the firmware's screens on the Mac (make preview): the same ui.cpp, fonts and images as on the device,
// written as BMP files in grey (full refresh) and dithered black and white (partial refresh).
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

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
}  // namespace store

namespace {

void write_bmp(const std::string &path, const uint8_t *frame, bool mono) {
  std::vector<uint8_t> grey(800 * 480);
  if (mono) {
    std::vector<uint8_t> m(sticky::Canvas::kMonoBytes);
    sticky::Canvas(const_cast<uint8_t *>(frame)).to_mono(m.data());
    for (int i = 0; i < 800 * 480; ++i) grey[i] = (m[i / 8] >> (7 - i % 8) & 1) ? 255 : 0;
  } else {
    for (int i = 0; i < 800 * 480; ++i) grey[i] = uint8_t((frame[i / 4] >> (6 - 2 * (i % 4)) & 3) * 85);
  }
  FILE *f = fopen(path.c_str(), "wb");
  const uint32_t data = 800 * 480 * 3, size = 54 + data;
  const uint8_t header[54] = {'B', 'M', uint8_t(size), uint8_t(size >> 8), uint8_t(size >> 16), uint8_t(size >> 24),
                              0, 0, 0, 0, 54, 0, 0, 0, 40, 0, 0, 0, 0x20, 0x03, 0, 0, 0xE0, 0x01, 0, 0, 1, 0, 24, 0};
  fwrite(header, 1, 54, f);
  for (int y = 479; y >= 0; --y)
    for (int x = 0; x < 800; ++x) {
      const uint8_t v = grey[y * 800 + x];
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
  for (int i = 0; i < 2; ++i) {
    ui::Screen s = base;
    s.view = ui::View::Menu;
    s.selected = uint8_t(i);
    shots.push_back({i ? "menu-tekenen" : "menu-weer", s});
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
  for (const Shot &shot : shots) {
    ui::render(shot.s, c);
    write_bmp(out + "/" + shot.name + ".bmp", frame, false);
    write_bmp(out + "/" + shot.name + "-bw.bmp", frame, true);
  }
  printf("%zu screens in %s\n", shots.size(), out.c_str());
}
