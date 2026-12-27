#include <cstring>
#include <initializer_list>
#include <string>

#include "check.h"
#include "weather.h"

using namespace sticky;

namespace {

constexpr int64_t kNow = 1798379100;  // 2026-12-27 14:45 CET
constexpr int64_t kHour = 1798376400;  // 14:00, the hour that contains kNow
constexpr int kOffset = 3600;

// Open-Meteo's answer for Haarlem on 2026-12-27 at 14:45 (trimmed units).
const char kSample[] =
    R"({"latitude":52.384,"longitude":4.64,"utc_offset_seconds":3600,"timezone":"Europe/Amsterdam",)"
    R"("current":{"time":1798379100,"interval":900,"temperature_2m":8.8,"apparent_temperature":4.8,"weather_code":3},)"
    R"("hourly":{"time":[1798376400,1798380000,1798383600,1798387200,1798390800,1798394400,1798398000,1798401600,)"
    R"(1798405200,1798408800,1798412400,1798416000],)"
    R"("apparent_temperature":[4.9,4.8,5.0,4.8,4.8,4.8,4.7,4.7,4.5,5.2,5.7,6.0],)"
    R"("precipitation_probability":[0,0,0,0,0,0,21,48,67,68,60,49],)"
    R"("precipitation":[0.00,0.00,0.00,0.00,0.00,0.00,0.00,0.20,0.80,0.30,0.10,0.00],)"
    R"("weather_code":[2,3,2,1,3,3,3,51,53,51,51,3],)"
    R"("snowfall":[0.00,0.00,0.00,0.00,0.00,0.00,0.00,0.00,0.00,0.00,0.00,0.00]}})";

// Dry, calm weather at a constant feels-like temperature: 12 hours from kHour.
Weather flat(float feels) {
  Weather w{};
  w.time = kNow;
  w.temperature_c = feels + 2;
  w.feels_like_c = feels;
  w.weather_code = 1;
  w.hour_count = kMaxHours;
  for (size_t i = 0; i < kMaxHours; i++) w.hours[i] = {kHour + int64_t(i) * 3600, feels, 0, 0, 0, 1};
  return w;
}

std::string clothes(const Advice &a) {
  std::string s;
  for (int i = 0; i < a.cloth_count; i++) {
    if (i) s += ",";
    s += cloth_id(a.clothes[i]);
  }
  return s;
}

}  // namespace

TEST(parses_open_meteo_sample) {
  Weather w;
  CHECK(parse_open_meteo(kSample, sizeof kSample - 1, w));
  CHECK_EQ(w.time, kNow);
  CHECK_NEAR(w.temperature_c, 8.8, 1e-4);
  CHECK_NEAR(w.feels_like_c, 4.8, 1e-4);
  CHECK_EQ(w.weather_code, 3);
  CHECK_EQ(w.hour_count, 12);
  CHECK_EQ(w.hours[0].time, kHour);
  CHECK_EQ(w.hours[11].time, 1798416000);
  CHECK_NEAR(w.hours[8].precipitation_mm, 0.8, 1e-4);
  CHECK_EQ(w.hours[8].precipitation_probability, 67);
  CHECK_EQ(w.hours[7].weather_code, 51);
  CHECK_NEAR(w.hours[2].feels_like_c, 5.0, 1e-4);

  const Advice a = advise(w);  // 14:45, coldest 4.8 until 17:xx, dry
  CHECK_STR(outfit_id(a.outfit), "jas");
  CHECK_STR(clothes(a), "jas,schoenen");
  CHECK_NEAR(a.feels_like_c, 4.8, 1e-4);
  CHECK(!a.rain && !a.heavy_rain && !a.snow);
  CHECK_STR(sky_id(sky_now(w)), "bewolkt");
  CHECK_STR(sky_id(sky_later(w, kOffset)), "beetje_regen");  // the hours 15:00-21:00: codes 2,1,3,3,3,51
}

TEST(rejects_incomplete_open_meteo) {
  Weather w;
  const char no_current_temp[] = R"({"current":{"time":1,"apparent_temperature":1,"weather_code":0},)"
                                 R"("hourly":{"time":[],"apparent_temperature":[],"precipitation_probability":[],)"
                                 R"("precipitation":[],"weather_code":[],"snowfall":[]}})";
  CHECK(!parse_open_meteo(no_current_temp, sizeof no_current_temp - 1, w));
  const char no_snowfall[] = R"({"current":{"time":1,"temperature_2m":1,"apparent_temperature":1,"weather_code":0},)"
                             R"("hourly":{"time":[],"apparent_temperature":[],"precipitation_probability":[],)"
                             R"("precipitation":[],"weather_code":[]}})";
  CHECK(!parse_open_meteo(no_snowfall, sizeof no_snowfall - 1, w));
  CHECK(!parse_open_meteo("not json", 8, w));
  CHECK(!parse_open_meteo(kSample, 100, w));  // truncated
}

TEST(null_hourly_values_count_as_missing) {
  const char json[] = R"({"current":{"time":100,"temperature_2m":10,"apparent_temperature":9,"weather_code":2},)"
                      R"("hourly":{"time":[0,3600],"apparent_temperature":[null,7],)"
                      R"("precipitation_probability":[null,10],"precipitation":[null,0.1],)"
                      R"("weather_code":[null,3],"snowfall":[null,0]}})";
  Weather w;
  CHECK(parse_open_meteo(json, sizeof json - 1, w));
  CHECK_EQ(w.hour_count, 2);
  CHECK_EQ(w.hours[0].precipitation_probability, 0);
  CHECK_NEAR(w.hours[0].precipitation_mm, 0, 0);
  CHECK_EQ(w.hours[0].weather_code, -1);
  CHECK_NEAR(advise(w).feels_like_c, 7, 1e-4);  // the null is skipped, 7 is the coldest
}

TEST(query_matches_parser) {
  const std::string q = kOpenMeteoQuery;
  for (const char *field : {"temperature_2m", "apparent_temperature", "precipitation_probability", "precipitation",
                            "weather_code", "snowfall", "timeformat=unixtime", "forecast_hours=12"})
    CHECK(q.find(field) != std::string::npos);
}

TEST(outfit_thresholds) {
  struct { float feels; const char *outfit, *clothes; } cases[] = {
      {30, "zomer", "t_shirt,korte_broek,sandalen"},
      {22, "zomer", "t_shirt,korte_broek,sandalen"},
      {21.9f, "trui", "trui,schoenen"},
      {17, "trui", "trui,schoenen"},
      {16.9f, "dunne_jas", "dunne_jas,schoenen"},
      {12, "dunne_jas", "dunne_jas,schoenen"},
      {11.9f, "jas", "jas,schoenen"},
      {4, "jas", "jas,schoenen"},
      {3.9f, "winterjas", "winterjas,schoenen"},  // 5.9 degrees on the screen: no muts
      {1, "winterjas", "winterjas,muts,schoenen"},  // 3 degrees
      {-2, "winterjas", "winterjas,muts,schoenen"},
      {-2.1f, "ijskoud", "winterjas,muts,sjaal,wanten"},
      {-10, "ijskoud", "winterjas,muts,sjaal,wanten"},
  };
  for (const auto &c : cases) {
    const Advice a = advise(flat(c.feels));
    CHECK_STR(outfit_id(a.outfit), c.outfit);
    CHECK_STR(clothes(a), c.clothes);
  }
}

TEST(muts_needs_cold_on_the_screen) {
  Weather w = flat(3);
  w.temperature_c = 9;  // windy: feels-like 3, the screen says 9
  CHECK_STR(clothes(advise(w)), "winterjas,schoenen");
  w.temperature_c = 3.5f;  // the screen says 4
  CHECK_STR(clothes(advise(w)), "winterjas,schoenen");
  w.temperature_c = 3.4f;  // the screen says 3
  CHECK_STR(clothes(advise(w)), "winterjas,muts,schoenen");
  w = flat(0);
  w.temperature_c = 6;  // feels-like 0 is cold enough on its own
  CHECK_STR(clothes(advise(w)), "winterjas,muts,schoenen");
}

TEST(coldest_feels_like_within_three_hours) {
  Weather w = flat(15);
  w.hours[3].feels_like_c = 3;  // 17:00, starts before 17:45: counts
  CHECK_STR(outfit_id(advise(w).outfit), "winterjas");
  w = flat(15);
  w.hours[4].feels_like_c = 3;  // 18:00: after the window
  CHECK_STR(outfit_id(advise(w).outfit), "dunne_jas");
  w = flat(15);
  w.feels_like_c = -3;  // the current value counts too
  CHECK_STR(outfit_id(advise(w).outfit), "ijskoud");
  w = flat(15);
  w.time = kHour + 3600 + 1;  // 15:00:01: the 14:00 hour is over
  w.hours[0].feels_like_c = 3;
  CHECK_STR(outfit_id(advise(w).outfit), "dunne_jas");
}

TEST(rain_thresholds) {
  Weather w = flat(15);
  w.hours[1].precipitation_probability = 49;
  w.hours[2].precipitation_mm = 0.29f;
  CHECK(!advise(w).rain);
  w.hours[1].precipitation_probability = 50;
  Advice a = advise(w);
  CHECK(a.rain && !a.heavy_rain);
  CHECK_STR(outfit_id(a.outfit), "regen");
  CHECK_STR(clothes(a), "regenjas,regenlaarzen");
  w = flat(25);
  w.hours[2].precipitation_mm = 0.3f;
  CHECK_STR(outfit_id(advise(w).outfit), "regen");  // warm rain is still rain
  w = flat(15);
  w.hours[0].precipitation_mm = 5;  // 14:00: the rain of 13:00-14:00, before now
  CHECK(!advise(w).rain);
  w.hours[4].precipitation_probability = 90;  // 18:00: 17:00-18:00, overlaps the window up to 17:45
  CHECK(advise(w).rain);
  w = flat(15);
  w.hours[5].precipitation_probability = 90;  // 19:00: 18:00-19:00, after the window
  CHECK(!advise(w).rain);
}

TEST(cold_rain_keeps_outfit_with_boots) {
  Weather w = flat(4);
  w.hours[1].precipitation_probability = 80;
  CHECK_STR(outfit_id(advise(w).outfit), "regen");  // 4 is not cold
  w = flat(3.9f);
  w.hours[1].precipitation_probability = 80;
  Advice a = advise(w);
  CHECK_STR(outfit_id(a.outfit), "winterjas");
  CHECK_STR(clothes(a), "winterjas,regenlaarzen");
  w = flat(1);
  w.hours[1].precipitation_probability = 80;
  CHECK_STR(clothes(advise(w)), "winterjas,muts,regenlaarzen");
  w = flat(-3);
  w.hours[1].precipitation_mm = 0.5f;
  a = advise(w);
  CHECK_STR(outfit_id(a.outfit), "ijskoud");
  CHECK_STR(clothes(a), "winterjas,muts,wanten,regenlaarzen");  // sjaal dropped
}

TEST(heavy_rain_always_boots) {
  Weather w = flat(1);
  w.hours[1].precipitation_mm = 2.0f;
  Advice a = advise(w);
  CHECK(a.rain && a.heavy_rain);
  CHECK_STR(clothes(a), "winterjas,muts,regenlaarzen");
  w.hours[1].precipitation_mm = 1.99f;
  CHECK(!advise(w).heavy_rain);
  w = flat(14);
  w.hours[2].precipitation_mm = 5;
  CHECK_STR(clothes(advise(w)), "regenjas,regenlaarzen");
}

TEST(snow_beats_rain) {
  Weather w = flat(-1);
  w.hours[1].snowfall_cm = 0.2f;
  w.hours[1].precipitation_probability = 90;
  w.hours[1].precipitation_mm = 3;
  Advice a = advise(w);
  CHECK(a.snow && a.rain && a.heavy_rain);
  CHECK_STR(outfit_id(a.outfit), "sneeuw");
  CHECK_STR(clothes(a), "winterjas,muts,snowboots");  // wanten only below -2
  w.hours[1].feels_like_c = -3;
  CHECK_STR(clothes(advise(w)), "winterjas,muts,wanten,snowboots");
  w = flat(2);
  w.weather_code = 73;  // snowing now, by code only
  CHECK_STR(outfit_id(advise(w).outfit), "sneeuw");
  w = flat(2);
  w.hours[2].weather_code = 85;
  CHECK_STR(outfit_id(advise(w).outfit), "sneeuw");
}

TEST(labels) {
  CHECK_STR(cloth_label(Cloth::TShirt), "t-shirt");
  CHECK_STR(cloth_label(Cloth::KorteBroek), "korte broek");
  CHECK_STR(cloth_label(Cloth::DunneJas), "dunne jas");
  CHECK_STR(cloth_label(Cloth::Regenlaarzen), "laarzen");
  CHECK_STR(cloth_label(Cloth::Snowboots), "laarzen");
  CHECK_STR(cloth_id(Cloth::Snowboots), "snowboots");
  CHECK_STR(cloth_id(Cloth::Sandalen), "sandalen");
  CHECK_STR(outfit_id(Outfit::DunneJas), "dunne_jas");
  CHECK_STR(outfit_id(Outfit::Sneeuw), "sneeuw");
}

TEST(wmo_table) {
  struct { int code; Sky sky; } cases[] = {
      {0, Sky::Zon}, {1, Sky::Zon}, {2, Sky::HalfBewolkt}, {3, Sky::Bewolkt}, {45, Sky::Mist}, {48, Sky::Mist},
      {51, Sky::BeetjeRegen}, {57, Sky::BeetjeRegen}, {61, Sky::BeetjeRegen}, {80, Sky::BeetjeRegen},
      {63, Sky::VeelRegen}, {65, Sky::VeelRegen}, {66, Sky::VeelRegen}, {67, Sky::VeelRegen},
      {81, Sky::VeelRegen}, {82, Sky::VeelRegen}, {71, Sky::Sneeuw}, {77, Sky::Sneeuw}, {85, Sky::Sneeuw},
      {86, Sky::Sneeuw}, {95, Sky::Onweer}, {99, Sky::Onweer}, {4, Sky::Bewolkt}, {-1, Sky::Bewolkt},
  };
  for (const auto &c : cases) CHECK_STR(sky_id(sky_from_wmo(c.code)), sky_id(c.sky));
  CHECK_STR(sky_id(Sky::HalfBewolkt), "half_bewolkt");
  CHECK_STR(sky_id(Sky::BeetjeRegen), "beetje_regen");
  CHECK_STR(sky_id(Sky::VeelRegen), "veel_regen");
}

TEST(later_is_worst_of_next_six_hours) {
  Weather w = flat(10);
  w.weather_code = 0;
  w.hours[1].weather_code = 95;  // 14:00-15:00, the current hour: does not count
  w.hours[7].weather_code = 63;  // 20:00-21:00, starts within 6 hours
  w.hours[8].weather_code = 95;  // 21:00-22:00, too far
  CHECK_STR(sky_id(sky_now(w)), "zon");
  CHECK_STR(sky_id(sky_later(w, kOffset)), "veel_regen");
}

TEST(later_stays_within_today) {
  Weather w = flat(10);
  const int64_t ten_pm = kHour + 8 * 3600;  // 22:00 CET
  w.time = ten_pm + 1800;
  for (size_t i = 0; i < kMaxHours; i++) w.hours[i] = {ten_pm + int64_t(i) * 3600, 10, 0, 0, 0, 0};
  w.hours[3].weather_code = 95;  // 00:00-01:00 tomorrow
  CHECK_STR(sky_id(sky_later(w, kOffset)), "zon");  // only 23:00-24:00 is left today
  w.time = ten_pm + 3600 + 1800;  // 23:30: nothing left today, so tomorrow's hours count
  CHECK_STR(sky_id(sky_later(w, kOffset)), "onweer");
  w.hour_count = 2;  // no hours after the current one at all
  w.weather_code = 3;
  CHECK_STR(sky_id(sky_later(w, kOffset)), "bewolkt");
}
