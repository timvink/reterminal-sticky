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
  CHECK_EQ(clock_interval(at(kMon, 6, 29)), 0);
  CHECK_EQ(clock_interval(at(kMon, 6, 30)), 5);
  CHECK_EQ(clock_interval(at(kMon, 7, 44)), 5);
  CHECK_EQ(clock_interval(at(kMon, 7, 45)), 1);
  CHECK_EQ(clock_interval(at(kMon, 9, 14)), 1);
  CHECK_EQ(clock_interval(at(kMon, 9, 15)), 0);
  CHECK_EQ(clock_interval(at(kFri, 13, 59)), 0);
  CHECK_EQ(clock_interval(at(kFri, 14, 0)), 5);
  CHECK_EQ(clock_interval(at(kFri, 19, 59)), 5);
  CHECK_EQ(clock_interval(at(kFri, 20, 0)), 0);
  CHECK(!clock_shown(at(kMon, 0, 0)));
  CHECK(clock_shown(at(kMon, 8, 0)));
}

TEST(weekend_clock_periods) {
  CHECK_EQ(clock_interval(at(kSat, 6, 30)), 0);
  CHECK_EQ(clock_interval(at(kSun, 6, 59)), 0);
  CHECK_EQ(clock_interval(at(kSun, 7, 0)), 5);
  CHECK_EQ(clock_interval(at(kSun, 7, 45)), 1);  // every minute on all days
  CHECK_EQ(clock_interval(at(kSat, 9, 15)), 5);
  CHECK_EQ(clock_interval(at(kSat, 11, 0)), 5);  // no gap at midday
  CHECK_EQ(clock_interval(at(kSat, 19, 59)), 5);
  CHECK_EQ(clock_interval(at(kSat, 20, 0)), 0);
}

TEST(weather_hours_and_due) {
  CHECK(!weather_hours(at(kMon, 5, 59)));
  CHECK(weather_hours(at(kMon, 6, 0)));
  CHECK(weather_hours(at(kSun, 20, 59)));
  CHECK(!weather_hours(at(kSun, 21, 0)));
  CHECK(weather_due(at(kMon, 12, 0), -1));
  CHECK(weather_due(at(kMon, 12, 0), 60));
  CHECK(weather_due(at(kMon, 12, 0), 30));   // a fetch at 11:30 (after a boot): back on the hour
  CHECK(!weather_due(at(kMon, 12, 0), 29));  // a boot at 11:31 fetched: the next is at 13:00
  CHECK(!weather_due(at(kMon, 12, 30), 30));  // fetched at 12:00
  CHECK(weather_due(at(kMon, 12, 1), 61));    // 12:00 was missed: at once
  CHECK(weather_due(at(kMon, 12, 30), 60));
  CHECK(!weather_due(at(kMon, 12, 59), 88));  // a boot at 11:31 fetched
  CHECK(!weather_due(at(kMon, 23, 0), 300));
}

TEST(wakes_every_minute_from_07_45) {
  CHECK_EQ(minutes_to_next_wake(App::Weer, at(kMon, 7, 45), 5), 1);
  CHECK_EQ(minutes_to_next_wake(App::Weer, at(kSun, 8, 31), 31), 1);
  CHECK_EQ(minutes_to_next_wake(App::Weer, at(kMon, 9, 14), 14), 1);  // 09:15 hides the clock on weekdays
  CHECK_EQ(minutes_to_next_wake(App::Weer, at(kSat, 9, 14), 14), 1);  // and goes to five minutes at weekends
}

TEST(wakes_on_the_five_minute_marks) {
  CHECK_EQ(minutes_to_next_wake(App::Weer, at(kMon, 6, 29), 29), 1);  // 06:30 shows the clock
  CHECK_EQ(minutes_to_next_wake(App::Weer, at(kMon, 6, 30), 30), 5);
  CHECK_EQ(minutes_to_next_wake(App::Weer, at(kMon, 6, 31), 31), 4);
  CHECK_EQ(minutes_to_next_wake(App::Weer, at(kMon, 7, 40), 40), 5);  // 07:45: every minute from then
  CHECK_EQ(minutes_to_next_wake(App::Weer, at(kSat, 15, 7), 7), 3);
  CHECK_EQ(minutes_to_next_wake(App::Weer, at(kFri, 19, 55), 55), 5);  // 20:00 hides the clock (and fetches)
}

TEST(wakes_for_weather_between_clock_periods) {
  // Monday 09:15, fetched at 09:00: the next fetch at 10:00.
  CHECK_EQ(minutes_to_next_wake(App::Weer, at(kMon, 9, 15), 15), 45);
  // 13:00 after a fetch: the clock at 14:00 is the next wake, and fetches then.
  CHECK_EQ(minutes_to_next_wake(App::Weer, at(kMon, 13, 0), 0), 60);
  // Never fetched in weather hours: right away.
  CHECK_EQ(minutes_to_next_wake(App::Weer, at(kMon, 10, 0), -1), 1);
  // Booted at 10:40 and fetched: 11:00 is too soon, 12:00 is the next.
  CHECK_EQ(minutes_to_next_wake(App::Weer, at(kMon, 10, 40), 0), 80);
}

TEST(sleeps_through_the_night) {
  // Monday 20:00 (clock just hidden), fetched now: the last fetch at 21:00 is outside weather hours, so midnight.
  CHECK_EQ(minutes_to_next_wake(App::Weer, at(kMon, 20, 0), 0), hm(4, 0));
  CHECK_EQ(minutes_to_next_wake(App::Weer, at(kMon, 21, 30), 90), hm(2, 30));
  // Tuesday 00:00, fetched at 20:00: next is the first fetch at 06:00.
  CHECK_EQ(minutes_to_next_wake(App::Weer, at(2, 0, 0), 240), hm(6, 0));
  // Saturday 06:00 after a fetch: the clock from 07:00.
  CHECK_EQ(minutes_to_next_wake(App::Weer, at(kSat, 6, 0), 0), 60);
}

TEST(agenda_fetches_every_half_hour_by_day) {
  CHECK(agenda_due(at(kMon, 10, 0), -1));
  CHECK(agenda_due(at(kMon, 10, 30), 30));
  CHECK(!agenda_due(at(kMon, 10, 30), 10));  // opened at 10:20: not again at 10:30
  CHECK(agenda_due(at(kMon, 11, 0), 40));
  CHECK(agenda_due(at(kMon, 10, 33), 33));   // a missed 10:30
  CHECK(!agenda_due(at(kMon, 10, 31), 1));
  CHECK(!agenda_due(at(kMon, 21, 0), 30));   // not at night
}

TEST(next_wake_per_app) {
  CHECK_EQ(minutes_to_next_wake(App::Agenda, at(kMon, 7, 45), 15), 15);  // the 08:00 fetch; no clock
  CHECK_EQ(minutes_to_next_wake(App::Agenda, at(kMon, 10, 20), 0), 40);  // opened at 10:20: 11:00
  CHECK_EQ(minutes_to_next_wake(App::Agenda, at(kMon, 20, 30), 0), hm(3, 30));  // midnight, for the date
  CHECK_EQ(minutes_to_next_wake(App::Agenda, at(kMon, 0, 0), 180), hm(6, 0));
  CHECK_EQ(minutes_to_next_wake(App::Tekenen, at(kMon, 7, 45), 15), 1440);
}
