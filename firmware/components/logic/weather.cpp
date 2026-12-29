#include "weather.h"

#include <cmath>

#include "cJSON.h"

namespace sticky {

const char kOpenMeteoQuery[] =
    "latitude=52.39&longitude=4.65"
    "&current=temperature_2m,apparent_temperature,weather_code"
    "&hourly=apparent_temperature,precipitation_probability,precipitation,weather_code,snowfall"
    "&timezone=Europe%2FAmsterdam&timeformat=unixtime&forecast_hours=12";

const char *sky_id(Sky sky) {
  static const char *const ids[kSkyCount] = {"zon",         "half_bewolkt", "bewolkt", "mist",
                                             "beetje_regen", "veel_regen",   "sneeuw",  "onweer"};
  return ids[static_cast<int>(sky)];
}

Sky sky_from_wmo(int code) {
  if (code == 0 || code == 1) return Sky::Zon;
  if (code == 2) return Sky::HalfBewolkt;
  if (code == 3) return Sky::Bewolkt;
  if (code == 45 || code == 48) return Sky::Mist;
  if ((code >= 51 && code <= 57) || code == 61 || code == 80) return Sky::BeetjeRegen;
  if (code == 63 || code == 65 || code == 66 || code == 67 || code == 81 || code == 82) return Sky::VeelRegen;
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return Sky::Sneeuw;
  if (code >= 95 && code <= 99) return Sky::Onweer;
  return Sky::Bewolkt;
}

namespace {

bool number(const cJSON *object, const char *name, double &out) {
  const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
  if (!cJSON_IsNumber(item)) return false;
  out = item->valuedouble;
  return true;
}

// Element i of an hourly array, or `missing` for null or a short array.
double element(const cJSON *array, int i, double missing) {
  const cJSON *item = cJSON_GetArrayItem(array, i);
  return cJSON_IsNumber(item) ? item->valuedouble : missing;
}

bool is_snow_code(int code) { return (code >= 71 && code <= 77) || code == 85 || code == 86; }

int64_t local_day(int64_t time, int utc_offset_s) {
  const int64_t t = time + utc_offset_s;
  return t >= 0 ? t / 86400 : (t - 86399) / 86400;
}


}  // namespace

bool parse_open_meteo(const char *json, size_t len, Weather &out) {
  cJSON *root = cJSON_ParseWithLength(json, len);
  if (root == nullptr) return false;
  bool ok = false;
  const cJSON *current = cJSON_GetObjectItemCaseSensitive(root, "current");
  const cJSON *hourly = cJSON_GetObjectItemCaseSensitive(root, "hourly");
  double time, temperature, feels, code;
  if (cJSON_IsObject(current) && cJSON_IsObject(hourly) && number(current, "time", time) &&
      number(current, "temperature_2m", temperature) && number(current, "apparent_temperature", feels) &&
      number(current, "weather_code", code)) {
    const char *names[] = {"time", "apparent_temperature", "precipitation_probability", "precipitation",
                           "weather_code", "snowfall"};
    const cJSON *arrays[6];
    ok = true;
    for (int i = 0; i < 6; i++) {
      arrays[i] = cJSON_GetObjectItemCaseSensitive(hourly, names[i]);
      ok = ok && cJSON_IsArray(arrays[i]);
    }
    if (ok) {
      out.time = static_cast<int64_t>(time);
      out.temperature_c = static_cast<float>(temperature);
      out.feels_like_c = static_cast<float>(feels);
      out.weather_code = static_cast<int>(code);
      out.hour_count = 0;
      const int n = cJSON_GetArraySize(arrays[0]);
      for (int i = 0; i < n && out.hour_count < kMaxHours; i++) {
        const cJSON *t = cJSON_GetArrayItem(arrays[0], i);
        if (!cJSON_IsNumber(t)) continue;
        Hour &h = out.hours[out.hour_count++];
        h.time = static_cast<int64_t>(t->valuedouble);
        h.feels_like_c = static_cast<float>(element(arrays[1], i, NAN));
        h.precipitation_probability = static_cast<int>(element(arrays[2], i, 0));
        h.precipitation_mm = static_cast<float>(element(arrays[3], i, 0));
        h.weather_code = static_cast<int>(element(arrays[4], i, -1));
        h.snowfall_cm = static_cast<float>(element(arrays[5], i, 0));
      }
    }
  }
  cJSON_Delete(root);
  return ok;
}

Sky sky_now(const Weather &w) { return sky_from_wmo(w.weather_code); }

Sky sky_later(const Weather &w, int utc_offset_s) {
  // An hourly weather code describes the hour before its time (Open-Meteo), so "later" is every such hour that
  // starts after now and within kAheadHours.
  const int64_t today = local_day(w.time, utc_offset_s);
  bool any_today = false, any = false;
  Sky worst_today = Sky::Zon, worst = Sky::Zon;
  for (size_t i = 0; i < w.hour_count; i++) {
    const Hour &h = w.hours[i];
    const int64_t start = h.time - 3600;
    if (start <= w.time || start >= w.time + kAheadHours * 3600 || h.weather_code < 0) continue;
    const Sky sky = sky_from_wmo(h.weather_code);
    if (!any || sky > worst) worst = sky;
    any = true;
    if (local_day(start, utc_offset_s) == today) {
      if (!any_today || sky > worst_today) worst_today = sky;
      any_today = true;
    }
  }
  if (any_today) return worst_today;
  return any ? worst : sky_now(w);
}

const char *outfit_id(Outfit outfit) {
  static const char *const ids[kOutfitCount] = {"zomer",     "trui",    "dunne_jas", "jas",
                                                "winterjas", "ijskoud", "regen",     "sneeuw"};
  return ids[static_cast<int>(outfit)];
}

const char *cloth_id(Cloth cloth) {
  static const char *const ids[kClothCount] = {
      "t_shirt", "korte_broek", "trui",     "dunne_jas", "jas",          "winterjas", "regenjas",
      "muts",    "sjaal",       "wanten",   "schoenen",  "regenlaarzen", "snowboots", "sandalen"};
  return ids[static_cast<int>(cloth)];
}

const char *cloth_label(Cloth cloth) {
  static const char *const labels[kClothCount] = {
      "t-shirt", "korte broek", "trui",   "dunne jas", "jas",     "winterjas", "regenjas",
      "muts",    "sjaal",       "wanten", "schoenen",  "laarzen", "laarzen",   "sandalen"};
  return labels[static_cast<int>(cloth)];
}

Advice advise(const Weather &w) {
  Advice a{};
  float coldest = w.feels_like_c;
  a.snow = is_snow_code(w.weather_code);
  for (size_t i = 0; i < w.hour_count; i++) {
    const Hour &h = w.hours[i];
    // Open-Meteo: the apparent temperature is the value at h.time; precipitation, its probability, snowfall and the
    // precipitation part of the weather code cover the hour before h.time. Outside is now through now + kAheadHours.
    if (h.time <= w.time) continue;
    if (h.time <= w.time + kAheadHours * 3600 && !std::isnan(h.feels_like_c) && h.feels_like_c < coldest)
      coldest = h.feels_like_c;
    if (h.time - 3600 >= w.time + kAheadHours * 3600) continue;
    a.rain = a.rain || h.precipitation_probability >= 50 || h.precipitation_mm >= 0.3f;
    a.heavy_rain = a.heavy_rain || h.precipitation_mm >= 2.0f;
    a.snow = a.snow || h.snowfall_cm > 0 || is_snow_code(h.weather_code);
  }
  a.feels_like_c = coldest;

  const bool cold = coldest < 4;       // winterjas
  const bool freezing = coldest < -2;  // sjaal and wanten
  // A muts by the temperature on the screen too: Haarlem's wind alone doesn't make it hat weather.
  const bool hat = std::lround(w.temperature_c) <= 3 || coldest <= 0;
  if (a.snow) a.outfit = Outfit::Sneeuw;
  else if (a.rain && !cold) a.outfit = Outfit::Regen;
  else if (coldest >= 22) a.outfit = Outfit::Zomer;
  else if (coldest >= 17) a.outfit = Outfit::Trui;
  else if (coldest >= 12) a.outfit = Outfit::DunneJas;
  else if (!cold) a.outfit = Outfit::Jas;
  else if (!freezing) a.outfit = Outfit::Winterjas;
  else a.outfit = Outfit::Ijskoud;

  using C = Cloth;
  Cloth list[5];
  int n = 0;
  const auto add = [&](Cloth c) { list[n++] = c; };
  switch (a.outfit) {
    case Outfit::Zomer: add(C::TShirt), add(C::KorteBroek), add(C::Sandalen); break;
    case Outfit::Trui: add(C::Trui), add(C::Schoenen); break;
    case Outfit::DunneJas: add(C::DunneJas), add(C::Schoenen); break;
    case Outfit::Jas: add(C::Jas), add(C::Schoenen); break;
    case Outfit::Winterjas:
      add(C::Winterjas);
      if (hat) add(C::Muts);
      add(C::Schoenen);
      break;
    case Outfit::Ijskoud: add(C::Winterjas), add(C::Muts), add(C::Sjaal), add(C::Wanten); break;
    case Outfit::Regen: add(C::Regenjas), add(C::Regenlaarzen); break;
    case Outfit::Sneeuw:
      add(C::Winterjas);
      if (hat) add(C::Muts);
      if (freezing) add(C::Wanten);
      add(C::Snowboots);
      break;
  }

  // Rain below 4 degrees: boots instead of shoes. Heavy rain is rain too, so it always gets boots; snow and the rain
  // outfit have them already.
  if (a.rain && a.outfit != Outfit::Sneeuw && a.outfit != Outfit::Regen) {
    bool replaced = false;
    for (int i = 0; i < n; i++) {
      if (list[i] == C::Schoenen) {
        list[i] = C::Regenlaarzen;
        replaced = true;
      }
    }
    if (!replaced) list[n++] = C::Regenlaarzen;
    if (n == 5) {  // ijskoud: the mascot still wears the scarf
      int out = 0;
      for (int i = 0; i < n; i++)
        if (list[i] != C::Sjaal) list[out++] = list[i];
      n = out;
    }
  }
  a.cloth_count = static_cast<uint8_t>(n);
  for (int i = 0; i < n; i++) a.clothes[i] = list[i];
  return a;
}

}  // namespace sticky
