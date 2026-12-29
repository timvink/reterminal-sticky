#include "schedule.h"

namespace sticky {

namespace {

constexpr int hm(int hour, int minute) { return hour * 60 + minute; }

struct Period { int start, end; };  // minutes of the day, end exclusive

// The one place to change the day. Every minute while the children get ready for school; on the five-minute marks
// the rest of the time people are around to read it.
constexpr Period kEveryMinute = {hm(7, 45), hm(9, 15)};
constexpr Period kWeekdayClock[] = {{hm(6, 30), hm(9, 15)}, {hm(14, 0), hm(20, 0)}};
constexpr Period kWeekendClock[] = {{hm(7, 0), hm(20, 0)}};
constexpr Period kWeather = {hm(6, 0), hm(21, 0)};

bool in(const Period &p, int minute) { return minute >= p.start && minute < p.end; }

template <int N>
bool in_any(const Period (&periods)[N], int minute) {
  for (const Period &p : periods)
    if (in(p, minute)) return true;
  return false;
}

}  // namespace

Moment add_minutes(Moment m, int minutes) {
  int total = m.minute_of_day + minutes;
  int days = total >= 0 ? total / 1440 : (total - 1439) / 1440;
  return {((m.weekday + days) % 7 + 7) % 7, total - days * 1440};
}

int clock_interval(Moment m) {
  if (in(kEveryMinute, m.minute_of_day)) return 1;
  const bool weekend = m.weekday == 0 || m.weekday == 6;
  const bool shown = weekend ? in_any(kWeekendClock, m.minute_of_day) : in_any(kWeekdayClock, m.minute_of_day);
  return shown ? 5 : 0;
}

bool weather_hours(Moment m) { return in(kWeather, m.minute_of_day); }

bool weather_due(Moment now, int minutes_since_weather) {
  return weather_hours(now) && (minutes_since_weather < 0 || minutes_since_weather - now.minute_of_day % 60 >= 30);
}

bool agenda_due(Moment now, int minutes_since_agenda) {
  return weather_hours(now) && (minutes_since_agenda < 0 || minutes_since_agenda - now.minute_of_day % 30 >= 15);
}

int minutes_to_next_wake(App app, Moment now, int minutes_since_fetch) {
  if (app == App::Tekenen) return 1440;
  for (int k = 1; k < 1440; k++) {
    const Moment t = add_minutes(now, k);
    const int since = minutes_since_fetch < 0 ? -1 : minutes_since_fetch + k;
    if (t.minute_of_day == 0) return k;
    if (app == App::Agenda) {
      if (agenda_due(t, since)) return k;
      continue;
    }
    const int interval = clock_interval(t);
    const bool was_shown = clock_shown(add_minutes(now, k - 1));
    if ((interval > 0 && (t.minute_of_day % interval == 0 || !was_shown)) || (interval == 0 && was_shown) ||
        weather_due(t, since))
      return k;
  }
  return 1440;
}

}  // namespace sticky
