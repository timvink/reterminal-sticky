// When the Sticky wakes on its own: the clock, the date and the weather. Pure C++: host-tested in firmware/test.
// Times are local wall-clock time (Europe/Amsterdam); the firmware turns a target into a sleep duration with mktime(),
// which takes care of daylight saving time.
#pragma once

namespace sticky {

struct Moment {
  int weekday;        // 0 = Sunday ... 6 = Saturday
  int minute_of_day;  // 0 ... 1439
};

// Adds minutes, rolling over into the next days.
Moment add_minutes(Moment m, int minutes);

// Whether the screen shows the clock at this minute. Outside these periods it shows the date instead, because a clock
// that isn't updated every minute would show a wrong time.
bool clock_shown(Moment m);

// Whether the weather is fetched at this time of day (it is not at night).
bool weather_hours(Moment m);

constexpr int kWeatherIntervalMin = 30;

// Minutes from `now` (the start of the current minute) to the next minute at which the screen must change, 1 ... 1440:
// a clock minute (also the one that hides the clock), midnight (the date), or the first minute in weather hours at
// which the last fetch is at least kWeatherIntervalMin old. minutes_since_weather < 0 means never fetched.
int minutes_to_next_wake(Moment now, int minutes_since_weather);

// Whether the weather should be fetched now.
bool weather_due(Moment now, int minutes_since_weather);

}  // namespace sticky
