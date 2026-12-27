// Hardware spike (`make flash SPIKE=1`): a serial console for checking the panel, touch, sleep and wake, a guided
// session that shows its instructions on the screen, and an autonomous power test that runs on battery and keeps its
// results in NVS. See docs/power.md for what it measured.
#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <sys/time.h>

#include "assets.h"
#include "board.h"
#include "display.h"
#include "driver/uart.h"
#include "driver/uart_vfs.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gfx.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sensors.h"
#include "touch.h"

namespace {

using sticky::Align;
using sticky::Canvas;
constexpr char kTag[] = "spike";

// --- Screens, re-rendered from this state (it survives deep sleep) ---------------------------------------------

enum Step : uint8_t { kNone, kTaps, kTouchWake, kGestureWake, kUnplug };
struct State {
  Step step;
  uint8_t taps;
  int16_t tap_x[8], tap_y[8];
  uint8_t woke_by;  // 0 timer, 1 touch, 2 button
};
RTC_DATA_ATTR State s_shown;  // what the panel shows
uint8_t *s_frame, *s_prev, *s_mono, *s_prev_mono;

void message(Canvas &c, int y, const char *text) {
  const char *lines[3];
  char storage[256];
  const int n = Canvas::wrap_text(assets::font::message, text, 760, 3, storage, sizeof storage, lines);
  for (int i = 0; i < n; ++i) c.text(assets::font::message, 400, y + i * 52, lines[i], Align::Center);
}

void render(const State &s, uint8_t *buf) {
  Canvas c(buf);
  c.clear();
  c.fill_rect(0, 0, 800, 3, 0);
  c.fill_rect(0, 477, 800, 3, 0);
  c.fill_rect(0, 0, 3, 480, 0);
  c.fill_rect(797, 0, 3, 480, 0);
  c.text(assets::font::date, 12, 40, "linksboven");
  c.text(assets::font::date, 788, 468, "rechtsonder", Align::Right);
  static const char *const kWake[] = {"de tijd", "aanraking", "een knop"};
  char line[200];
  switch (s.step) {
    case kNone:
    case kTaps:
      for (int l = 0; l < 4; ++l) {
        c.fill_rect(120 + l * 140, 60, 140, 110, uint8_t(l));
        snprintf(line, sizeof line, "%d", l);
        c.text(assets::font::black64, 190 + l * 140, 240, line, Align::Center);
      }
      message(c, 310, "Tik op de vier hoeken: linksboven, rechtsboven, rechtsonder, linksonder.");
      for (int i = 0; i < s.taps && i < 8; ++i) {  // a cross where each tap landed
        c.fill_rect(s.tap_x[i] - 20, s.tap_y[i] - 3, 40, 6, 0);
        c.fill_rect(s.tap_x[i] - 3, s.tap_y[i] - 20, 6, 40, 0);
      }
      break;
    case kTouchWake:
      message(c, 160, "Hij slaapt nu. Tik één keer op het scherm om hem wakker te maken.");
      break;
    case kGestureWake:
      snprintf(line, sizeof line, "Wakker door %s. Hij slaapt weer: tik nu twee keer snel achter elkaar.",
               kWake[s.woke_by]);
      message(c, 160, line);
      break;
    case kUnplug:
      snprintf(line, sizeof line, "Wakker door %s. Haal nu de USB-kabel los: de meting duurt 15 minuten. "
               "Na 15 minuten de kabel er weer in.", kWake[s.woke_by]);
      message(c, 120, line);
      break;
  }
}

// Shows `next` with a partial refresh from what the panel shows (or a grey refresh), and remembers it.
void show(const State &next, bool grey) {
  render(next, s_frame);
  if (grey) {
    display::show_gray4(s_frame);
  } else {
    render(s_shown, s_prev);
    Canvas(s_frame).to_mono(s_mono);
    Canvas(s_prev).to_mono(s_prev_mono);
    display::show_mono(s_mono, s_prev_mono);
  }
  s_shown = next;
}

// --- Power test ------------------------------------------------------------------------------------------------

struct Sample {
  int64_t t_ms;  // wall clock, survives deep sleep
  sensors::Battery b;
};
struct Record {
  Sample a, b;
  int32_t samples;
  float sum, min, max;  // of the sampled current
};

// Each phase isolates one suspect for the deep-sleep floor; judged by the coulomb counter's change.
enum Phase : uint8_t { kPanelAwake, kApp, kTimerOnly, kAwakeIdle, kRailOff, kLatchOnly, kDone };
const char *const kPhaseNames[] = {
    "deep sleep, panel left awake after reset", "deep sleep as the app (panel asleep)", "deep sleep, timer wake only",
    "awake, idle", "deep sleep, panel rail off", "deep sleep, latch pins only, timer only"};
constexpr int kPhaseSeconds = 150;
RTC_DATA_ATTR Phase s_phase = kDone;
RTC_DATA_ATTR Sample s_phase_start;
Sample s_wake_sample;  // taken first thing after a wake, so the gauge's current is the sleep's

int64_t now_ms() {
  timeval tv;
  gettimeofday(&tv, nullptr);
  return int64_t(tv.tv_sec) * 1000 + tv.tv_usec / 1000;
}

Sample sample() {
  Sample s = {now_ms(), {}};
  sensors::battery(s.b);
  return s;
}

void save(Phase p, const Record &r) {
  nvs_handle_t h;
  if (nvs_open("ptest", NVS_READWRITE, &h) != ESP_OK) return;
  char key[8];
  snprintf(key, sizeof key, "p%d", int(p));
  nvs_set_blob(h, key, &r, sizeof r);
  nvs_commit(h);
  nvs_close(h);
}

void print_results() {
  nvs_handle_t h;
  if (nvs_open("ptest", NVS_READONLY, &h) != ESP_OK) return;
  for (int p = kPanelAwake; p < kDone; ++p) {
    char key[8];
    snprintf(key, sizeof key, "p%d", p);
    Record r;
    size_t len = sizeof r;
    if (nvs_get_blob(h, key, &r, &len) != ESP_OK) continue;
    const double minutes = (r.b.t_ms - r.a.t_ms) / 60000.0;
    const int counts = r.b.b.raw_coulomb_count - r.a.b.raw_coulomb_count;  // 0.1 mAh each
    printf("RESULT \"%s\": %.2f min, %d->%d mV, remaining %.1f->%.1f mAh, raw cc %d->%d (%.1f mA), "
           "current at wake %.1f mA, average %.1f mA\n",
           kPhaseNames[p], minutes, r.a.b.millivolts, r.b.b.millivolts, r.a.b.remaining_mah, r.b.b.remaining_mah,
           r.a.b.raw_coulomb_count, r.b.b.raw_coulomb_count, minutes > 0 ? counts * 0.1 * 60 / minutes : 0.0,
           r.b.b.current_ma, r.b.b.average_current_ma);
  }
  nvs_close(h);
}

void hold(gpio_num_t pin, int level) {
  gpio_hold_dis(pin);
  gpio_set_level(pin, level);
  gpio_set_direction(pin, GPIO_MODE_OUTPUT);
  gpio_set_level(pin, level);
  gpio_hold_en(pin);
}

[[noreturn]] void deep_phase(Phase p) {
  touch::power_off();
  if (p == kApp) show(s_shown, true);  // a refresh ends with the controller's deep sleep command
  s_phase = p;
  s_phase_start = sample();
  const uint64_t us = kPhaseSeconds * 1000000ULL;
  if (p == kPanelAwake || p == kApp) board::deep_sleep(us, false, false, 0);
  // The rest wake on the timer only and hold the pins themselves.
  hold(pin::kPowerHold, 1);
  hold(pin::kPowerLock, 1);
  if (p != kLatchOnly) {
    hold(pin::kChargeEnable, 0);
    for (gpio_num_t pin : {pin::kEpdPower, pin::kEpdReset, pin::kEpdCs}) hold(pin, p == kRailOff ? 0 : 1);
    for (gpio_num_t pin : {pin::kTouchPower, pin::kTouchReset, pin::kMicPower, pin::kSdPower, pin::kSdCs,
                           pin::kBuzzer}) {
      hold(pin, 0);
    }
  }
  gpio_deep_sleep_hold_en();
  esp_sleep_enable_timer_wakeup(us);
  ESP_LOGI(kTag, "Phase %d: deep sleep", int(p));
  esp_deep_sleep_start();
}

void next_phase(Phase done, const Sample &end) {
  if (!board::usb_powered()) save(done, {s_phase_start, end, 0, 0, 0, 0});
  Phase next = Phase(done + 1);
  if (next == kAwakeIdle && !board::usb_powered()) {
    s_phase = kAwakeIdle;
    s_phase_start = sample();
    vTaskDelay(pdMS_TO_TICKS(kPhaseSeconds * 1000));
    save(kAwakeIdle, {s_phase_start, sample(), 0, 0, 0, 0});
    next = kRailOff;
  }
  if (next < kDone && !board::usb_powered()) deep_phase(next);
  s_phase = kDone;
  ESP_LOGI(kTag, "Power test done; switching off");
  board::power_off();
}

// Continues after a deep-sleep phase, or waits for USB to go and starts.
void power_test() {
  if (s_phase < kDone && board::woke_from_deep_sleep()) return next_phase(s_phase, s_wake_sample);
  ESP_LOGI(kTag, "Power test: unplug USB to start");
  while (board::usb_powered()) vTaskDelay(pdMS_TO_TICKS(1000));
  nvs_flash_erase_partition("nvs");
  nvs_flash_init();
  vTaskDelay(pdMS_TO_TICKS(5000));  // let the charger's current die away
  deep_phase(kPanelAwake);
}

// --- Guided session --------------------------------------------------------------------------------------------

uint8_t wake_reason() {
  if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_EXT1) return 0;
  return (esp_sleep_get_ext1_wakeup_status() & (1ULL << pin::kTouchInt)) ? 1 : 2;
}

[[noreturn]] void sleep_for_touch(bool gesture) {
  touch::init();
  touch::wait_idle();
  if (gesture) {
    ESP_LOGI(kTag, "gesture mode: %d", touch::enter_gesture_mode());
    vTaskDelay(pdMS_TO_TICKS(100));
  }
  board::deep_sleep(1800 * 1000000ULL, true, true, touch::int_active_level());
}

void session() {
  State s = {};
  s.step = kTaps;
  show(s, true);
  touch::init();
  for (int64_t end = esp_timer_get_time() + 1800 * 1000000LL; s.taps < 4 && esp_timer_get_time() < end;) {
    int x, y;
    if (touch::poll_tap(x, y)) {
      s.tap_x[s.taps] = int16_t(x);
      s.tap_y[s.taps] = int16_t(y);
      ++s.taps;
      show(s, false);
    }
    vTaskDelay(pdMS_TO_TICKS(30));
  }
  s.step = kTouchWake;
  show(s, false);
  sleep_for_touch(false);
}

// After a deep-sleep wake during the session.
void session_continue() {
  State s = s_shown;
  s.woke_by = wake_reason();
  ESP_LOGI(kTag, "Session step %d woke by %d", s.step, s.woke_by);
  if (s.step == kTouchWake) {
    s.step = kGestureWake;
    show(s, false);
    sleep_for_touch(true);
  }
  s.step = kUnplug;
  show(s, false);
  power_test();
}

// --- Console ---------------------------------------------------------------------------------------------------

void info() {
  sensors::Battery b = {};
  const bool ok = sensors::battery(b);
  float t = 0;
  const bool tok = sensors::room_temperature(t);
  std::time_t rtc = 0;
  const bool rok = sensors::rtc_read(rtc);
  ESP_LOGI(kTag, "panel=%s usb=%d wake=%d", display::controller_name(), board::usb_powered(),
           int(esp_sleep_get_wakeup_cause()));
  ESP_LOGI(kTag, "battery ok=%d %d mV, %.1f mA (avg %.1f), %d %%, %.1f/%.1f mAh, raw cc %d, status 0x%04x", ok,
           b.millivolts, b.current_ma, b.average_current_ma, b.state_of_charge, b.remaining_mah, b.full_mah,
           b.raw_coulomb_count, b.status);
  ESP_LOGI(kTag, "room ok=%d %.2f C, rtc ok=%d %lld", tok, t, rok, (long long)rtc);
}

void console() {
  uart_driver_install(UART_NUM_0, 256, 0, 0, nullptr, 0);
  uart_vfs_dev_use_driver(UART_NUM_0);
  printf("READY commands: i (info), U (guided session), P (power test), R (results), t<sec> (taps)\n");
  char line[32];
  while (fgets(line, sizeof line, stdin)) {
    const int arg = atoi(line + 1);
    switch (line[0]) {
      case 'i': info(); break;
      case 'U': session(); break;
      case 'W': {
        State st = {};
        st.step = kTouchWake;
        show(st, true);
        sleep_for_touch(false);
      }
      case 'P': power_test(); break;
      case 'R': print_results(); break;
      case 't':
        touch::init();
        for (int64_t end = esp_timer_get_time() + (arg > 0 ? arg : 20) * 1000000LL; esp_timer_get_time() < end;) {
          int x, y;
          touch::poll_tap(x, y);
          vTaskDelay(pdMS_TO_TICKS(30));
        }
        break;
      default: break;
    }
    printf("OK %c\n", line[0]);
  }
}

}  // namespace

extern "C" void app_main() {
  ESP_ERROR_CHECK(board::init());
  if (nvs_flash_init() != ESP_OK) {
    nvs_flash_erase();
    nvs_flash_init();
  }
  ESP_ERROR_CHECK(sensors::init());
  if (board::woke_from_deep_sleep() && s_phase < kDone) s_wake_sample = sample();
  ESP_ERROR_CHECK(display::init());
  float t;
  if (sensors::room_temperature(t)) display::set_temperature(t);
  s_frame = static_cast<uint8_t *>(heap_caps_malloc(Canvas::kBytes, MALLOC_CAP_SPIRAM));
  s_prev = static_cast<uint8_t *>(heap_caps_malloc(Canvas::kBytes, MALLOC_CAP_SPIRAM));
  s_mono = static_cast<uint8_t *>(heap_caps_malloc(Canvas::kMonoBytes, MALLOC_CAP_SPIRAM));
  s_prev_mono = static_cast<uint8_t *>(heap_caps_malloc(Canvas::kMonoBytes, MALLOC_CAP_SPIRAM));
  info();
  print_results();
  if (board::woke_from_deep_sleep()) {
    ESP_LOGI(kTag, "Woke: cause %d, ext1 0x%llx", int(esp_sleep_get_wakeup_cause()),
             esp_sleep_get_ext1_wakeup_status());
    if (s_phase != kDone) power_test();
    if (s_shown.step == kTouchWake || s_shown.step == kGestureWake) session_continue();
  } else {
    s_shown = {};
  }
  console();
}
