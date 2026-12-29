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

// How often the clock on the screen changes at this minute: every minute (1), on the five-minute marks (5), or not at
// all (0): then the date takes its place.
int clock_interval(Moment m);
inline bool clock_shown(Moment m) { return clock_interval(m) > 0; }

// Whether the weather is fetched at this time of day (it is not at night).
bool weather_hours(Moment m);

// Whether the weather should be fetched now, in weather hours: on the hour, or later in the hour if that was missed
// (the menu was open, a late wake), unless the last fetch was under 30 minutes before the hour (a boot just before it).
// minutes_since_weather < 0 means never fetched.
bool weather_due(Moment now, int minutes_since_weather);

// Whether the agenda should be fetched now: every half hour in the weather's hours, or later in the half hour if that
// was missed, unless the last fetch was under 15 minutes before it (Agenda was just opened). < 0: never fetched.
bool agenda_due(Moment now, int minutes_since_agenda);

// The app the screen shows while the Sticky sleeps.
enum class App { Weer, Agenda, Tekenen };

// Minutes from `now` (the start of the current minute) to the next minute at which the screen must change, 1 ... 1440.
// Weer: a clock update (also the one that hides the clock), midnight (the date), or a weather fetch. Agenda: midnight
// (today moves) or an agenda fetch. Tekenen: nothing changes, so 1440. minutes_since_fetch is of that app's data.
int minutes_to_next_wake(App app, Moment now, int minutes_since_fetch);

}  // namespace sticky
