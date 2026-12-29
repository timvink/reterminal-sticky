// Calendar arithmetic without timegm(), which newlib lacks.
#pragma once

#include <cstdint>
#include <ctime>

// Days since 1970-01-01 of a proleptic Gregorian date (Howard Hinnant's days_from_civil).
inline int64_t days_from_civil(int y, int m, int d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const int yoe = int(y - era * 400);
  const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

// The date of a day number from days_from_civil (Howard Hinnant's civil_from_days).
inline void civil_from_days(int64_t z, int &y, int &m, int &d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const int doe = int(z - era * 146097);
  const int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int mp = (5 * doy + 2) / 153;
  d = doy - (153 * mp + 2) / 5 + 1;
  m = mp < 10 ? mp + 3 : mp - 9;
  y = int(yoe + era * 400) + (m <= 2);
}

// 0 = Sunday ... 6 = Saturday; 1970-01-01 was a Thursday.
inline int weekday_from_days(int64_t z) { return int(((z + 4) % 7 + 7) % 7); }

// A broken-down time read as UTC.
inline std::time_t utc_seconds(const std::tm &t) {
  return std::time_t(days_from_civil(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday) * 86400 + t.tm_hour * 3600 +
                     t.tm_min * 60 + t.tm_sec);
}
