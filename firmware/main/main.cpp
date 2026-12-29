// The Sticky's apps (docs/spec.md): Weer, Agenda, Tekenen and the menu, and when to sleep (docs/power.md).
//
// Between events the chip is in deep sleep. What the panel shows is kept in RTC memory as a ui::Screen, so each wake
// can draw that frame again and refresh only what changed. On USB power it stays awake.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <sys/time.h>

#include "assets.h"
#include "board.h"
#include "civil.h"
#include "config.h"
#include "display.h"
#include "drawings.h"
#include "agenda.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mic.h"
#include "net.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "schedule.h"
#include "secrets.h"
#include "sensors.h"
#include "store.h"
#include "tilt.h"
#include "touch.h"
#include "ui.h"
#include "weather.h"

namespace {

constexpr char kTag[] = "sticky";
constexpr int64_t kSecond = 1000000;
constexpr int kMenuTimeoutS = 60;      // then back to the active app
constexpr int kWeerAwakeS = 20;        // on battery, each app stays awake this long after the last input
constexpr int kAgendaAwakeS = 60;
constexpr int kTekenenAwakeS = 300;
constexpr int kMaxPartials = 30;        // then a full refresh, against ghosting
constexpr int kPollMs = 20;
constexpr int kDebounceMs = 30;
constexpr int kWeatherMaxAgeS = 6 * 3600;  // older weather isn't shown: the clothes could be wrong

// --- State that survives deep sleep ----------------------------------------------------------------------------

struct Saved {
  ui::Screen shown;          // what the panel shows
  bool shown_valid;          // false after a cold boot: unknown, so the next refresh is a full one
  uint16_t partials;         // partial refreshes since the last full one
  ui::View app;              // the active app: what the screen shows while it sleeps
  int64_t last_fetch;        // unix time of the last weather fetch attempt, 0 = never
  int64_t weather_time;      // of the last good one
  ui::Weather weather;       // from the last good fetch
  int64_t agenda_fetch;      // unix time of the last agenda fetch attempt, 0 = never
  uint32_t agenda_stamp;     // counts changes of the stored agenda
  int64_t wake_at_us;        // unix time the timer should wake it, 0 = none
};
RTC_DATA_ATTR Saved s;

uint8_t *s_frame, *s_prev, *s_mono, *s_prev_mono;
bool s_time_ok = false;  // the system time is right (RTC read and plausible, or SNTP)

// --- Time ------------------------------------------------------------------------------------------------------

std::time_t now() { return std::time(nullptr); }

std::tm local(std::time_t t) {
  std::tm lt;
  localtime_r(&t, &lt);
  return lt;
}

sticky::Moment moment(const std::tm &lt) { return {lt.tm_wday, lt.tm_hour * 60 + lt.tm_min}; }

// Seconds east of UTC at t.
int utc_offset(std::time_t t) { return int(utc_seconds(local(t)) - t); }

// Whole minutes on the clock since a fetch (0 = never: -1), so a fetch at 07:30:05 is due again at 08:00:00.
int minutes_since(int64_t fetch, std::time_t t) { return fetch == 0 ? -1 : int(t / 60 - fetch / 60); }

// The time from the PCF8563, which keeps time through deep sleep far better than the chip's RC oscillator.
void load_time() {
  std::time_t t;
  s_time_ok = sensors::rtc_read(t) && t > 1767225600;  // after 2026-01-01
  if (s_time_ok) {
    timeval tv = {t, 0};
    settimeofday(&tv, nullptr);
  }
  ESP_LOGI(kTag, "Clock %s", s_time_ok ? "from the RTC" : "unknown");
}

// --- Weather ---------------------------------------------------------------------------------------------------

void fetch_weather() {
  s.last_fetch = now();
  if (!net::connect()) return;
  if (net::sync_time()) {
    s_time_ok = true;
    s.last_fetch = now();
  }
  char url[512];
  snprintf(url, sizeof url, "https://api.open-meteo.com/v1/forecast?%s", sticky::kOpenMeteoQuery);
  net::Response r = net::request("GET", url, nullptr, nullptr, nullptr, 0, 16384);
  net::disconnect();
  sticky::Weather w;
  if (r.status == 200 && sticky::parse_open_meteo(reinterpret_cast<const char *>(r.body), r.len, w)) {
    const sticky::Advice a = sticky::advise(w);
    s.weather_time = now();
    ui::Weather &u = s.weather;
    u.valid = true;
    u.temperature = int8_t(lroundf(w.temperature_c));
    u.sky_now = uint8_t(sticky::sky_now(w));
    u.sky_later = uint8_t(sticky::sky_later(w, utc_offset(now())));
    u.outfit = uint8_t(a.outfit);
    u.cloth_count = a.cloth_count;
    for (int i = 0; i < 4; ++i) u.clothes[i] = i < a.cloth_count ? uint8_t(a.clothes[i]) : 0;
    ESP_LOGI(kTag, "Weather: %.1f C (feels %.1f), outfit %s%s%s%s, now %s, later %s", w.temperature_c,
             a.feels_like_c, sticky::outfit_id(a.outfit), a.rain ? ", rain" : "", a.heavy_rain ? ", heavy" : "",
             a.snow ? ", snow" : "", sticky::sky_id(sticky::Sky(u.sky_now)), sticky::sky_id(sticky::Sky(u.sky_later)));
  } else {
    ESP_LOGW(kTag, "Weather fetch failed (%d)", r.status);
  }
  net::release(r);
}

// --- Agenda ----------------------------------------------------------------------------------------------------

void fetch_agenda() {
  s.agenda_fetch = now();
  if (!net::connect()) return;
  if (net::sync_time()) {
    s_time_ok = true;
    s.agenda_fetch = now();
  }
  char url[256];
  snprintf(url, sizeof url, "%s/api/agenda", config::kDrawingsUrl);
  net::Response r = net::request("GET", url, secrets::kDrawingsToken, nullptr, nullptr, 0, 16384);
  net::disconnect();
  static sticky::Agenda a;  // 3 KB: not on the stack
  if (r.status == 200 && sticky::parse_agenda(reinterpret_cast<const char *>(r.body), r.len, a)) {
    const bool changed = store::save_agenda(a);
    if (changed) ++s.agenda_stamp;
    ESP_LOGI(kTag, "Agenda from day %ld%s", long(a.start), changed ? "" : ", unchanged");
  } else {
    ESP_LOGW(kTag, "Agenda fetch failed (%d)", r.status);
  }
  net::release(r);
}

// --- Screen ----------------------------------------------------------------------------------------------------

void follow_date(ui::Screen &w, const std::tm &lt) {
  w.year = int16_t(lt.tm_year + 1900);
  w.month = uint8_t(lt.tm_mon + 1);
  w.day = uint8_t(s_time_ok ? lt.tm_mday : 0);  // 0: no date either
  w.weekday = uint8_t(lt.tm_wday);
}

// Which way up the Sticky hangs (tilt.h), and releases the IMU's rotation interrupt so a next turn can wake it.
uint8_t rotation(uint8_t current) {
  float x, y, z;
  if (!sensors::gravity(x, y, z)) return current;
  sensors::clear_rotation_interrupt();
  const uint8_t r = sticky::rotation_from_gravity(x, y, z, current);
  if (r != current) ESP_LOGI(kTag, "Gravity %.2f %.2f %.2f: rotation %d", x, y, z, r);
  return r;
}

// The fields that follow the clock and the fetched data. Weer: the clock shows while awake, and while asleep only in
// its hours. Agenda: today and the agenda's version.
void follow(ui::Screen &w, bool awake) {
  w.rotation = rotation(w.rotation);
  const std::time_t t = now();
  const std::tm lt = local(t);
  if (w.view == ui::View::Agenda) {
    follow_date(w, lt);
    w.agenda_stamp = s.agenda_stamp;
    return;
  }
  if (w.view != ui::View::Weer) return;
  follow_date(w, lt);
  const bool clock = s_time_ok && (awake || sticky::clock_shown(moment(lt)));
  w.hour = int8_t(clock ? lt.tm_hour : -1);
  w.minute = int8_t(clock ? lt.tm_min : 0);
  w.character = uint8_t(assets::kCharacterCount ? lt.tm_yday % assets::kCharacterCount : 0);
  w.weather = s.weather;
  if (t - s.weather_time > kWeatherMaxAgeS) w.weather.valid = false;
}

// A full (grey) refresh when the picture changes: another app, new weather or character, a changed agenda or a new
// day on it, a drawing. A full refresh (1.5 s) clears the faint trace partial ones leave, but is too slow for opening
// the menu, Tekenen's notes or picking a day in the Agenda; opening an app gets one, which also cleans up after the
// menu.
bool needs_full(const ui::Screen &from, const ui::Screen &to) {
  if (from.rotation != to.rotation) return true;  // every pixel moves
  if (from.view != to.view) return to.view != ui::View::Menu && !(to.view == ui::View::Tekenen && to.note != ui::Note::None);
  switch (to.view) {
    case ui::View::Weer:
      return memcmp(&from.weather, &to.weather, sizeof to.weather) != 0 || from.character != to.character;
    case ui::View::Agenda:
      return from.agenda_stamp != to.agenda_stamp || from.day != to.day;
    case ui::View::Tekenen:
      return to.note == ui::Note::None && (from.note != ui::Note::None || from.drawing != to.drawing);
    case ui::View::Menu: break;
  }
  return false;
}

void present(const ui::Screen &want, bool force_full = false) {
  if (s.shown_valid && want == s.shown && !force_full) return;
  sticky::Canvas frame(s_frame);
  ui::render(want, frame);
  const bool full = force_full || !s.shown_valid || s.partials >= kMaxPartials || needs_full(s.shown, want);
  esp_err_t err;
  if (full) {
    err = display::show_gray4(s_frame);
    s.partials = 0;
  } else {
    sticky::Canvas prev(s_prev);
    ui::render(s.shown, prev);  // the frame on the panel, drawn again: it may not be in memory after deep sleep
    frame.to_mono(s_mono);
    prev.to_mono(s_prev_mono);
    err = display::show_mono(s_mono, s_prev_mono);
    ++s.partials;
  }
  s.shown = want;
  s.shown_valid = err == ESP_OK;  // after a failed refresh the panel's content is unknown: the next one is full
}

// --- Input -----------------------------------------------------------------------------------------------------

enum class Key : uint8_t { None, Ai, Up, Down };

struct Input {
  enum Kind : uint8_t { None, Press, Release, Tap } kind = None;
  Key key = Key::None;
  int held_ms = 0;  // Release
  int x = 0, y = 0;  // Tap
};

class Buttons {
 public:
  // A button held since boot (the wake press) is ignored until it is released.
  Buttons() {
    for (int i = 0; i < 3; ++i) ignore_[i] = down_[i] = level(i);
  }
  Input poll() {
    const int64_t t = esp_timer_get_time();
    for (int i = 0; i < 3; ++i) {
      const bool d = level(i);
      if (d == down_[i] || t - changed_[i] < kDebounceMs * 1000) continue;  // the AI button has no RC filter
      down_[i] = d;
      changed_[i] = t;
      if (ignore_[i]) {
        ignore_[i] = d;
        continue;
      }
      Input in;
      in.key = Key(i + 1);
      if (d) {
        since_[i] = t;
        in.kind = Input::Press;
      } else {
        in.kind = Input::Release;
        in.held_ms = int((t - since_[i]) / 1000);
      }
      return in;
    }
    return {};
  }
  bool down(Key k) const { return down_[int(k) - 1]; }

 private:
  static bool level(int i) {
    static const gpio_num_t pins[] = {pin::kButtonAi, pin::kButtonUp, pin::kButtonDown};
    return gpio_get_level(pins[i]) == 0;
  }
  bool down_[3], ignore_[3];
  int64_t since_[3] = {}, changed_[3] = {};
};

// --- Tekenen ---------------------------------------------------------------------------------------------------

ui::Note error_note(const char *error) {
  if (strcmp(error, "not_understood") == 0) return ui::Note::NotUnderstood;
  // refused: OpenAI's moderation, content-policy or IP filters; rejected: the service's own check for a 4-year-old.
  if (strcmp(error, "refused") == 0 || strcmp(error, "rejected") == 0) return ui::Note::Refused;
  return ui::Note::Failed;
}

// Uploads a recording and waits for the drawing. Returns what to show next.
ui::Note make_drawing(const uint8_t *wav, size_t wav_bytes) {
  if (!net::connect()) return ui::Note::Offline;
  char url[256];
  snprintf(url, sizeof url, "%s/api/drawings", config::kDrawingsUrl);
  net::Response r = net::request("POST", url, secrets::kDrawingsToken, "audio/wav", wav, wav_bytes, 2048);
  sticky::DrawingInfo info;
  const int status = r.status;
  const bool ok = status == 202 && sticky::parse_drawing(reinterpret_cast<const char *>(r.body), r.len, info);
  net::release(r);
  if (!ok) {
    net::disconnect();
    ESP_LOGW(kTag, "Upload failed: HTTP %d", status);
    return status == 0 ? ui::Note::Offline : status == 429 ? ui::Note::Busy : ui::Note::Failed;
  }
  ESP_LOGI(kTag, "Drawing %s submitted", info.id);
  ui::Note note = ui::Note::Failed;
  snprintf(url, sizeof url, "%s/api/drawings/%s", config::kDrawingsUrl, info.id);
  // Poll for at most 2 minutes (a drawing takes 7-20 s); three failed requests in a row mean the service is gone.
  const int64_t deadline = esp_timer_get_time() + 120 * kSecond;
  for (int failures = 0; info.status == sticky::DrawingStatus::Pending && esp_timer_get_time() < deadline;) {
    vTaskDelay(pdMS_TO_TICKS(2000));
    r = net::request("GET", url, secrets::kDrawingsToken, nullptr, nullptr, 0, 2048);
    const bool got = r.status == 200 && sticky::parse_drawing(reinterpret_cast<const char *>(r.body), r.len, info);
    net::release(r);
    failures = got ? 0 : failures + 1;
    if (failures == 3) {
      net::disconnect();
      return ui::Note::Offline;
    }
  }
  if (info.status == sticky::DrawingStatus::Done) {
    snprintf(url, sizeof url, "%s/api/drawings/%s.raw", config::kDrawingsUrl, info.id);
    r = net::request("GET", url, secrets::kDrawingsToken, nullptr, nullptr, 0, store::kFrameBytes);
    if (r.status == 200 && r.len == store::kFrameBytes && store::add(info.id, info.prompt, r.body) == ESP_OK)
      note = ui::Note::None;
    net::release(r);
  } else if (info.status == sticky::DrawingStatus::Failed) {
    note = error_note(info.error);
  }
  ESP_LOGI(kTag, "Drawing %s: prompt \"%s\", error \"%s\"", info.id, info.prompt, info.error);
  net::disconnect();
  return note;
}

// Tekenen opens on the microphone screen; DOWN goes to the drawings.
void open_tekenen(ui::Screen &w) {
  w.view = ui::View::Tekenen;
  w.drawing = 0;
  w.note = ui::Note::Intro;
}

// Opens an app from the menu; it stays the active app until another is chosen.
void open_app(ui::Screen &w, ui::View app) {
  s.app = app;
  if (app == ui::View::Tekenen) {
    open_tekenen(w);
    return;
  }
  w.view = app;
  w.agenda_day = 0;
}

void open_menu(ui::Screen &w) {
  w.view = ui::View::Menu;
  w.selected = uint8_t(s.app);
}

// Back to the active app from the menu, as it was; the Agenda back to today.
void back_to_app(ui::Screen &w) {
  w.view = s.app;
  w.agenda_day = 0;
}

int awake_seconds(ui::View v) {
  return v == ui::View::Agenda ? kAgendaAwakeS : v == ui::View::Tekenen ? kTekenenAwakeS : kWeerAwakeS;
}

// --- Battery history -------------------------------------------------------------------------------------------

// Once an hour on battery the gauge's figures go into NVS, so `make logs` after a day on battery shows the real
// drain (docs/power.md). The last 72 hours are kept.
struct Reading {
  int32_t time;
  uint16_t millivolts;
  uint16_t remaining_mah10;  // 0.1 mAh
};
constexpr int kHistory = 72;
RTC_DATA_ATTR int32_t s_last_reading;

void record_battery(const sensors::Battery &b) {
  const std::time_t t = now();
  if (!s_time_ok || t - s_last_reading < 3600) return;
  s_last_reading = int32_t(t);
  Reading h[kHistory] = {};
  size_t len = sizeof h;
  nvs_handle_t nvs;
  if (nvs_open("battery", NVS_READWRITE, &nvs) != ESP_OK) return;
  nvs_get_blob(nvs, "history", h, &len);
  memmove(h, h + 1, sizeof h - sizeof h[0]);
  h[kHistory - 1] = {int32_t(t), uint16_t(b.millivolts), uint16_t(lroundf(b.remaining_mah * 10))};
  nvs_set_blob(nvs, "history", h, sizeof h);
  nvs_commit(nvs);
  nvs_close(nvs);
}

void print_battery_history() {
  Reading h[kHistory] = {};
  size_t len = sizeof h;
  nvs_handle_t nvs;
  if (nvs_open("battery", NVS_READONLY, &nvs) != ESP_OK) return;
  nvs_get_blob(nvs, "history", h, &len);
  nvs_close(nvs);
  for (int i = 1; i < kHistory; ++i) {
    if (h[i - 1].time == 0 || h[i].time <= h[i - 1].time) continue;
    const float hours = float(h[i].time - h[i - 1].time) / 3600.0f;
    const float used = float(h[i - 1].remaining_mah10 - h[i].remaining_mah10) / 10.0f;
    const std::tm lt = local(h[i].time);
    ESP_LOGI(kTag, "Battery %02d-%02d %02d:%02d %d mV %.1f mAh: %.2f mA average over the hour before",
             lt.tm_mday, lt.tm_mon + 1, lt.tm_hour, lt.tm_min, h[i].millivolts, h[i].remaining_mah10 / 10.0f,
             used / hours);
  }
}

// --- Sleep -----------------------------------------------------------------------------------------------------

[[noreturn]] void sleep_until_next_wake() {
  ui::Screen want = s.shown;
  back_to_app(want);
  if (want.view == ui::View::Tekenen && want.note != ui::Note::None) want.note = ui::Note::Intro;  // a drawing stays
  follow(want, false);  // hides the clock outside its hours
  present(want);
  const std::time_t t = now();
  std::tm target = local(t);
  const sticky::App app = s.app == ui::View::Agenda ? sticky::App::Agenda
                          : s.app == ui::View::Tekenen ? sticky::App::Tekenen
                                                       : sticky::App::Weer;
  const int k = sticky::minutes_to_next_wake(app, moment(target),
                                             minutes_since(app == sticky::App::Agenda ? s.agenda_fetch : s.last_fetch, t));
  target.tm_sec = 0;
  target.tm_min += k;
  target.tm_isdst = -1;
  const std::time_t wake = mktime(&target);
  timeval tv;
  gettimeofday(&tv, nullptr);
  // A second past the minute: the RC clock that times deep sleep may run a little fast.
  s.wake_at_us = (int64_t(wake) + 1) * kSecond;
  const int64_t us = s.wake_at_us - (int64_t(tv.tv_sec) * kSecond + tv.tv_usec);
  touch::power_off();
  ESP_LOGI(kTag, "Awake %lld ms", esp_timer_get_time() / 1000);
  board::deep_sleep(uint64_t(std::max<int64_t>(us, kSecond)));
}

// --- The app ---------------------------------------------------------------------------------------------------

void run(esp_sleep_wakeup_cause_t cause, uint64_t ext1) {
  const bool turned = ext1 & (1ULL << pin::kImuInt);
  const bool by_user = (ext1 & ~(1ULL << pin::kImuInt)) != 0;
  const bool cold = !board::woke_from_deep_sleep();
  if (cold) {
    s = {};
    print_battery_history();
  }
  ESP_LOGI(kTag, "%s, USB %s", cold ? "Cold boot" : by_user ? "Woken by input" : turned ? "Woken by a turn" : "Woken by the timer",
           board::usb_powered() ? "on" : "off");

  // The RC clock that times deep sleep drifts, so a timer wake can come early, by several seconds after an hour.
  // More than a second early it sleeps again, which costs less than waiting; otherwise it waits.
  if (cause == ESP_SLEEP_WAKEUP_TIMER && s_time_ok && s.wake_at_us != 0) {
    timeval tv;
    gettimeofday(&tv, nullptr);
    const int64_t early_us = s.wake_at_us - (int64_t(tv.tv_sec) * kSecond + tv.tv_usec);
    if (early_us > kSecond) board::deep_sleep(uint64_t(early_us));
    if (early_us > 0) vTaskDelay(pdMS_TO_TICKS(early_us / 1000 + 1));
  }

  bool interactive = by_user || cold || board::usb_powered();
  if (interactive && touch::init() != ESP_OK) ESP_LOGW(kTag, "No touch");
  Buttons buttons;
  ui::Screen want = s.shown_valid ? s.shown : ui::Screen{};
  if (!s.shown_valid) want.view = s.app;  // after a failed refresh too: the app its wake was scheduled for
  if (by_user) open_menu(want);  // any button opens the menu
  follow(want, interactive);
  if (cold) present(want, true);  // something on the screen at once; the weather follows

  // A timer wake or a cold boot counts as long idle, so it sleeps again as soon as the screen is done.
  int64_t last_input = by_user ? esp_timer_get_time() : -3600 * kSecond;
  ui::View last_view = want.view;
  int64_t recording_since = 0;
  int last_minute = -1;
  for (;;) {
    const std::time_t t = now();
    const std::tm lt = local(t);
    const int64_t idle_s = (esp_timer_get_time() - last_input) / kSecond;
    // The menu times out back to the active app; the Agenda back to today.
    if (want.view == ui::View::Menu && idle_s >= kMenuTimeoutS) back_to_app(want);
    if (want.view == ui::View::Agenda && idle_s >= kAgendaAwakeS) want.agenda_day = 0;
    // Once a minute, and when an app opens: the active app's data, when due. Only that app's: the others fetch when
    // they are opened.
    bool fetched = false;
    if (lt.tm_min != last_minute || want.view != last_view) {
      const bool opened = want.view != last_view;
      last_minute = lt.tm_min;
      last_view = want.view;
      if (opened) {  // what it has first, then what the fetch brings
        follow(want, interactive || board::usb_powered());
        present(want);
      }
      if (want.view == ui::View::Weer) {
        const int since = minutes_since(s.last_fetch, t);
        // None, or too old to show (another app was active): fetch now, also at night. Not more than every 10 min.
        const bool stale = !s.weather.valid || t - s.weather_time > kWeatherMaxAgeS;
        const bool missing = stale && (since < 0 || since >= 10);
        if (missing || sticky::weather_due(moment(lt), since)) {
          fetch_weather();
          fetched = true;
        }
      } else if (want.view == ui::View::Agenda) {
        const int since = minutes_since(s.agenda_fetch, t);
        const bool missing = store::agenda() == nullptr && (since < 0 || since >= 10);
        if (missing || (opened && (since < 0 || since >= 30)) || sticky::agenda_due(moment(lt), since))
          fetch_agenda();
      }
      float c;
      if (sensors::room_temperature(c)) display::set_temperature(c);
    }
    follow(want, interactive || board::usb_powered());
    present(want, fetched);  // a weather fetch also clears the ghosting of the minute updates

    if (!board::usb_powered() && want.view != ui::View::Menu && recording_since == 0 &&
        idle_s >= awake_seconds(want.view)) {
      sensors::Battery b;
      if (sensors::battery(b)) {
        ESP_LOGI(kTag, "Battery %d %%, %d mV, %.1f mA", b.state_of_charge, b.millivolts, b.current_ma);
        record_battery(b);
      }
      sleep_until_next_wake();
    }
    if (!interactive && board::usb_powered()) {
      interactive = true;
      touch::init();
    }

    // Input, until the next second.
    const int64_t until = esp_timer_get_time() + kSecond;
    while (esp_timer_get_time() < until) {
      Input in = buttons.poll();
      int x, y;
      if (in.kind == Input::None && interactive && touch::poll_tap(x, y)) {
        sticky::from_panel(want.rotation, x, y);  // to the coordinates the screen is drawn in
        in.kind = Input::Tap;
        in.x = x;
        in.y = y;
      }
      // Tekenen: a recording runs from the AI press until its release or mic::kMaxSeconds.
      if (recording_since != 0 && ((in.kind == Input::Release && in.key == Key::Ai) || !mic::recording())) {
        recording_since = 0;
        size_t bytes;
        float seconds;
        const uint8_t *wav = mic::stop(bytes, seconds);
        if (seconds < 0.5f) {
          open_tekenen(want);  // too short to say anything
        } else {
          want.note = ui::Note::Working;
          present(want);
          want.note = make_drawing(wav, bytes);
          want.drawing = 0;
          if (want.note == ui::Note::None && store::count() == 0) want.note = ui::Note::Intro;
        }
        last_input = esp_timer_get_time();
        break;
      }
      if (in.kind == Input::None || recording_since != 0) {
        vTaskDelay(pdMS_TO_TICKS(kPollMs));
        continue;
      }
      last_input = esp_timer_get_time();
      if (in.kind == Input::Tap) {  // a touch opens the menu; in the menu it opens a tile; the Agenda's week strip
        if (want.view == ui::View::Menu) {
          const int tile = ui::menu_tile_at(want, in.x, in.y);
          if (tile >= 0) open_app(want, ui::View(tile));
        } else if (want.view != ui::View::Agenda || !ui::agenda_tap(want, in.x, in.y)) {
          open_menu(want);
        }
        break;
      }
      switch (want.view) {
        case ui::View::Weer:
          if (in.kind == Input::Release) open_menu(want);
          break;
        case ui::View::Agenda:  // UP and DOWN go through the days, AI opens the menu
          if (in.kind != Input::Release) break;
          if (in.key == Key::Ai) open_menu(want);
          else ui::agenda_step(want, in.key == Key::Down ? 1 : -1);
          break;
        case ui::View::Menu:
          if (in.kind != Input::Release) break;
          if (in.key == Key::Ai) open_app(want, ui::View(want.selected));
          else want.selected = uint8_t((want.selected + (in.key == Key::Down ? 1 : ui::kAppCount - 1)) % ui::kAppCount);
          break;
        case ui::View::Tekenen:
          if (in.key == Key::Ai && in.kind == Input::Press && mic::start()) {
            recording_since = esp_timer_get_time();
            want.note = ui::Note::Listening;
          } else if (in.kind == Input::Release && in.key != Key::Ai) {
            // DOWN to older drawings, UP to newer ones and from the newest back to the microphone.
            const int d = (want.note == ui::Note::None ? want.drawing : -1) + (in.key == Key::Down ? 1 : -1);
            if (d < 0 || store::count() == 0) {
              want.note = ui::Note::Intro;
            } else {
              want.drawing = uint8_t(std::min(d, store::count() - 1));
              want.note = ui::Note::None;
            }
          }
          break;
      }
      break;
    }
  }
}

}  // namespace

extern "C" void app_main() {
  // First, before anything can sleep and overwrite them.
  const esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  const uint64_t ext1 = cause == ESP_SLEEP_WAKEUP_EXT1 ? esp_sleep_get_ext1_wakeup_status() : 0;
  esp_log_level_set("*", ESP_LOG_INFO);
  esp_log_level_set("gpio", ESP_LOG_WARN);
  ESP_ERROR_CHECK(board::init());
  // The clock drops to 40 MHz while it waits. No automatic light sleep: it would float every pin it doesn't
  // explicitly keep (the power latch, the panel's and touch's rails), see docs/power.md.
  esp_pm_config_t pm = {.max_freq_mhz = 160, .min_freq_mhz = 40, .light_sleep_enable = false};
  esp_pm_configure(&pm);
  if (nvs_flash_init() != ESP_OK) {
    nvs_flash_erase();
    nvs_flash_init();
  }
  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);  // Europe/Amsterdam
  tzset();
  ESP_ERROR_CHECK(sensors::init());
  load_time();
  ESP_ERROR_CHECK(display::init());
  ESP_ERROR_CHECK(store::init());
  ESP_ERROR_CHECK(mic::init());
  s_frame = static_cast<uint8_t *>(heap_caps_malloc(sticky::Canvas::kBytes, MALLOC_CAP_SPIRAM));
  s_prev = static_cast<uint8_t *>(heap_caps_malloc(sticky::Canvas::kBytes, MALLOC_CAP_SPIRAM));
  s_mono = static_cast<uint8_t *>(heap_caps_malloc(sticky::Canvas::kMonoBytes, MALLOC_CAP_SPIRAM));
  s_prev_mono = static_cast<uint8_t *>(heap_caps_malloc(sticky::Canvas::kMonoBytes, MALLOC_CAP_SPIRAM));
  float c;
  if (sensors::room_temperature(c)) display::set_temperature(c);
  run(cause, ext1);
}
