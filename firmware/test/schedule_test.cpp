#include "check.h"
#include "schedule.h"

using namespace sticky;

namespace {

constexpr int kSun = 0, kMon = 1, kFri = 5, kSat = 6;
constexpr int hm(int h, int m) { return h * 60 + m; }
Moment at(int weekday, int h, int m) { return {weekday, hm(h, m)}; }

}  // namespace

TEST(add_minutes_rolls_over_days) {
  Moment m = add_minutes(at(kSat, 23, 59), 1);
  CHECK_EQ(m.weekday, kSun);
  CHECK_EQ(m.minute_of_day, 0);
  m = add_minutes(at(kSun, 0, 0), -1);
  CHECK_EQ(m.weekday, kSat);
  CHECK_EQ(m.minute_of_day, hm(23, 59));
  m = add_minutes(at(kMon, 10, 0), 3 * 1440 + 5);
  CHECK_EQ(m.weekday, 4);
  CHECK_EQ(m.minute_of_day, hm(10, 5));
}

TEST(weekday_clock_periods) {
  CHECK(!clock_shown(at(kMon, 6, 29)));
  CHECK(clock_shown(at(kMon, 6, 30)));
  CHECK(clock_shown(at(kMon, 8, 59)));
  CHECK(!clock_shown(at(kMon, 9, 0)));
  CHECK(!clock_shown(at(kFri, 13, 59)));
  CHECK(clock_shown(at(kFri, 14, 0)));
  CHECK(clock_shown(at(kFri, 19, 59)));
  CHECK(!clock_shown(at(kFri, 20, 0)));
  CHECK(!clock_shown(at(kMon, 0, 0)));
}

TEST(weekend_clock_periods) {
  CHECK(!clock_shown(at(kSat, 6, 30)));
  CHECK(!clock_shown(at(kSun, 6, 59)));
  CHECK(clock_shown(at(kSun, 7, 0)));
  CHECK(clock_shown(at(kSat, 11, 0)));  // no gap at midday
  CHECK(clock_shown(at(kSat, 19, 59)));
  CHECK(!clock_shown(at(kSat, 20, 0)));
}

TEST(weather_hours_and_due) {
  CHECK(!weather_hours(at(kMon, 5, 59)));
  CHECK(weather_hours(at(kMon, 6, 0)));
  CHECK(weather_hours(at(kSun, 20, 59)));
  CHECK(!weather_hours(at(kSun, 21, 0)));
  CHECK(weather_due(at(kMon, 12, 0), -1));
  CHECK(!weather_due(at(kMon, 12, 0), 29));
  CHECK(weather_due(at(kMon, 12, 0), 30));
  CHECK(!weather_due(at(kMon, 23, 0), 300));
}

TEST(wakes_every_minute_while_the_clock_shows) {
  CHECK_EQ(minutes_to_next_wake(at(kMon, 7, 15), 5), 1);
  CHECK_EQ(minutes_to_next_wake(at(kMon, 8, 59), 5), 1);  // 09:00 hides the clock
  CHECK_EQ(minutes_to_next_wake(at(kMon, 6, 29), 5), 1);  // 06:30 shows it
}

TEST(wakes_for_weather_between_clock_periods) {
  // Monday 09:00, last fetch 10 minutes ago: next fetch at 09:20.
  CHECK_EQ(minutes_to_next_wake(at(kMon, 9, 0), 10), 20);
  // 13:50, fetched 5 minutes ago: the clock at 14:00 comes before the next fetch at 14:15.
  CHECK_EQ(minutes_to_next_wake(at(kMon, 13, 50), 5), 10);
  // Never fetched in weather hours: right away.
  CHECK_EQ(minutes_to_next_wake(at(kMon, 10, 0), -1), 1);
}

TEST(sleeps_through_the_night) {
  // Monday 20:00 (clock just hidden), fetched 2 minutes ago: fetches at 20:28 and 20:58, then midnight for the date.
  CHECK_EQ(minutes_to_next_wake(at(kMon, 20, 0), 2), 28);
  CHECK_EQ(minutes_to_next_wake(at(kMon, 20, 58), 0), hm(3, 2));  // 21:00 ends weather hours: midnight
  CHECK_EQ(minutes_to_next_wake(at(kMon, 21, 30), 60), hm(2, 30));
  // Tuesday 00:00, fetched at 20:58: next is the first fetch at 06:00.
  CHECK_EQ(minutes_to_next_wake(at(2, 0, 0), 182), hm(6, 0));
  // Saturday 00:00: the same, the weekend clock starts later than the weather.
  CHECK_EQ(minutes_to_next_wake(at(kSat, 0, 0), 182), hm(6, 0));
  // Saturday 06:00 after a fetch: 06:30, then the clock from 07:00.
  CHECK_EQ(minutes_to_next_wake(at(kSat, 6, 0), 0), 30);
  CHECK_EQ(minutes_to_next_wake(at(kSat, 6, 30), 0), 30);
}
