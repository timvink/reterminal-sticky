// Weather data from Open-Meteo, the icon for it, and what to wear. Pure C++: host-tested in firmware/test.
#pragma once

#include <cstddef>
#include <cstdint>

namespace sticky {

// Weather icons (assets/weather/<id>.png), in order of increasing severity: "straks" shows the worst one.
enum class Sky : uint8_t { Zon, HalfBewolkt, Bewolkt, Mist, BeetjeRegen, VeelRegen, Sneeuw, Onweer };
constexpr int kSkyCount = 8;
const char *sky_id(Sky sky);  // "zon", "half_bewolkt", ...
Sky sky_from_wmo(int code);   // the table in docs/weer-layout.md; unknown codes give Bewolkt

// One hourly entry of Open-Meteo. The apparent temperature is the value at `time`; precipitation, its
// probability, snowfall and (for precipitation) the weather code describe the hour before `time`.
struct Hour {
  int64_t time;                   // unix seconds, on the hour
  float feels_like_c;             // apparent temperature
  float precipitation_mm;         // over the hour before
  int precipitation_probability;  // percent
  float snowfall_cm;
  int weather_code;               // WMO
};

constexpr size_t kMaxHours = 12;

// How far ahead "straks" and the clothes look: about a school morning, from leaving the house.
constexpr int kAheadHours = 4;

struct Weather {
  int64_t time;  // unix seconds of Open-Meteo's "current" block
  float temperature_c;
  float feels_like_c;
  int weather_code;
  size_t hour_count;
  Hour hours[kMaxHours];  // ascending, starting with the hour that contains `time`
};

// The query string (after "?") that parse_open_meteo() expects: Haarlem, unix times, kMaxHours hours.
extern const char kOpenMeteoQuery[];

// Parses the JSON body of https://api.open-meteo.com/v1/forecast?<kOpenMeteoQuery>. False if a field is missing.
bool parse_open_meteo(const char *json, size_t len, Weather &out);

// "nu": the current weather code. "straks": the worst sky over the hours that start after now and within kAheadHours,
// only those of the same local day (utc_offset_s), unless none are left today.
Sky sky_now(const Weather &w);
Sky sky_later(const Weather &w, int utc_offset_s);

enum class Outfit : uint8_t { Zomer, Trui, DunneJas, Jas, Winterjas, Ijskoud, Regen, Sneeuw };
constexpr int kOutfitCount = 8;
const char *outfit_id(Outfit outfit);  // "zomer", "trui", "dunne_jas", ... (assets/pokemon/<mascot>/<id>.png)

enum class Cloth : uint8_t {
  TShirt, KorteBroek, Trui, DunneJas, Jas, Winterjas, Regenjas, Muts, Sjaal, Wanten, Schoenen, Regenlaarzen,
  Snowboots, Sandalen,
};
constexpr int kClothCount = 14;
const char *cloth_id(Cloth cloth);     // "t_shirt", ... (assets/clothes/<id>.png)
const char *cloth_label(Cloth cloth);  // the Dutch word under the icon, docs/weer-layout.md

struct Advice {
  Outfit outfit;
  uint8_t cloth_count;  // 1..4
  Cloth clothes[4];
  float feels_like_c;  // the coldest feels-like temperature it was based on
  bool rain, heavy_rain, snow;
};

// The spec's table: the coldest feels-like temperature from now through the next kAheadHours, with the rain, heavy rain
// and snow overrides over the same time, and the clothing row (a muts also needs the current temperature <= 3 C
// or feels-like <= 0 C).
Advice advise(const Weather &w);

}  // namespace sticky
