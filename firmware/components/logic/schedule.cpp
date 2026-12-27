#include "schedule.h"

namespace sticky {

namespace {

constexpr int hm(int hour, int minute) { return hour * 60 + minute; }

struct Period { int start, end; };  // minutes of the day, end exclusive

// The one place to change the day: when people are around to read the clock.
constexpr Period kWeekdayClock[] = {{hm(6, 30), hm(9, 0)}, {hm(14, 0), hm(20, 0)}};
constexpr Period kWeekendClock[] = {{hm(7, 0), hm(20, 0)}};
constexpr Period kWeather = {hm(6, 0), hm(21, 0)};

bool in(const Period &p, int minute) { return minute >= p.start && minute < p.end; }

}  // namespace

Moment add_minutes(Moment m, int minutes) {
  int total = m.minute_of_day + minutes;
  int days = total >= 0 ? total / 1440 : (total - 1439) / 1440;
  return {((m.weekday + days) % 7 + 7) % 7, total - days * 1440};
}

bool clock_shown(Moment m) {
  if (m.weekday == 0 || m.weekday == 6) {
    for (const Period &p : kWeekendClock)
      if (in(p, m.minute_of_day)) return true;
    return false;
  }
  for (const Period &p : kWeekdayClock)
    if (in(p, m.minute_of_day)) return true;
  return false;
}

bool weather_hours(Moment m) { return in(kWeather, m.minute_of_day); }

bool weather_due(Moment now, int minutes_since_weather) {
  return weather_hours(now) && (minutes_since_weather < 0 || minutes_since_weather >= kWeatherIntervalMin);
}

int minutes_to_next_wake(Moment now, int minutes_since_weather) {
  for (int k = 1; k < 1440; k++) {
    const Moment t = add_minutes(now, k);
    if (clock_shown(t) || clock_shown(add_minutes(now, k - 1)) || t.minute_of_day == 0 ||
        weather_due(t, minutes_since_weather < 0 ? -1 : minutes_since_weather + k))
      return k;
  }
  return 1440;
}

}  // namespace sticky
