#include "agenda.h"

#include <cstdio>
#include <cstring>

#include "cJSON.h"
#include "civil.h"

namespace sticky {

namespace {

constexpr const char *kIconIds[kAgendaIconCount] = {
    "ster",       "gym",         "zwemmen",     "verjaardag", "kerst", "pasen",  "koningsdag", "oud_en_nieuw",
    "sinterklaas", "vakantie",   "feest",       "hart",       "voetbal", "muziek", "dokter",   "school",
    "logeren",    "uitje",
};

// "YYYY-MM-DD" as days since 1970-01-01, or false.
bool parse_date(const cJSON *item, int32_t &days) {
  int y, m, d;
  char tail;
  if (!cJSON_IsString(item) || std::sscanf(item->valuestring, "%4d-%2d-%2d%c", &y, &m, &d, &tail) != 3 || m < 1 ||
      m > 12 || d < 1 || d > 31)
    return false;
  days = int32_t(days_from_civil(y, m, d));
  return true;
}

// "HH:MM" as minutes after midnight; null (or anything else) is all day.
int16_t parse_time(const cJSON *item) {
  int h, m;
  char tail;
  if (!cJSON_IsString(item) || std::sscanf(item->valuestring, "%2d:%2d%c", &h, &m, &tail) != 2 || h < 0 || h > 23 ||
      m < 0 || m > 59)
    return -1;
  return int16_t(h * 60 + m);
}

// Copies s into out, cut at a UTF-8 character boundary.
void copy_utf8(const char *s, char *out, size_t size) {
  size_t n = std::strlen(s);
  if (n >= size) {
    n = size - 1;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) n--;
  }
  std::memcpy(out, s, n);
  out[n] = '\0';
}

}  // namespace

const char *agenda_icon_id(AgendaIcon icon) { return kIconIds[static_cast<int>(icon)]; }

AgendaIcon agenda_icon_from_id(const char *id) {
  for (int i = 0; i < kAgendaIconCount; i++)
    if (id != nullptr && std::strcmp(id, kIconIds[i]) == 0) return AgendaIcon(i);
  return AgendaIcon::Ster;
}

bool parse_agenda(const char *json, size_t len, Agenda &out) {
  std::memset(&out, 0, sizeof out);  // padding too: a saved agenda is compared byte by byte
  cJSON *root = cJSON_ParseWithLength(json, len);
  const cJSON *days = cJSON_GetObjectItemCaseSensitive(root, "days");
  bool ok = cJSON_IsObject(root) && parse_date(cJSON_GetObjectItemCaseSensitive(root, "start"), out.start) &&
            cJSON_IsArray(days) && cJSON_GetArraySize(days) == kAgendaDays;
  for (int i = 0; ok && i < kAgendaDays; i++) {
    const cJSON *day = cJSON_GetArrayItem(days, i);
    const cJSON *events = cJSON_GetObjectItemCaseSensitive(day, "events");
    int32_t date;
    ok = parse_date(cJSON_GetObjectItemCaseSensitive(day, "date"), date) && date == out.start + i &&
         cJSON_IsArray(events);
    if (!ok) break;
    AgendaDay &d = out.days[i];
    const cJSON *event;
    cJSON_ArrayForEach(event, events) {
      if (d.count == kAgendaEvents) break;
      const cJSON *title = cJSON_GetObjectItemCaseSensitive(event, "title");
      const cJSON *icon = cJSON_GetObjectItemCaseSensitive(event, "icon");
      if (!cJSON_IsString(title) || title->valuestring[0] == '\0') continue;
      AgendaEvent &e = d.events[d.count++];
      copy_utf8(title->valuestring, e.title, sizeof e.title);
      e.minute = parse_time(cJSON_GetObjectItemCaseSensitive(event, "time"));
      e.icon = agenda_icon_from_id(cJSON_IsString(icon) ? icon->valuestring : nullptr);
    }
  }
  cJSON_Delete(root);
  return ok;
}

}  // namespace sticky
