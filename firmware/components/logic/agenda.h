// The family calendar from the homelab's GET /api/agenda (docs/spec.md, "Agenda"): this week and next week, at most
// four events a day. Pure C++: host-tested in firmware/test.
#pragma once

#include <cstddef>
#include <cstdint>

namespace sticky {

// Event icons (assets/agenda/<id>.png and assets/agenda_klein/<id>.png). Ster is the default.
enum class AgendaIcon : uint8_t {
  Ster, Gym, Zwemmen, Verjaardag, Kerst, Pasen, Koningsdag, OudEnNieuw, Sinterklaas, Vakantie, Feest, Hart, Voetbal,
  Muziek, Dokter, School, Logeren, Uitje,
};
constexpr int kAgendaIconCount = 18;
const char *agenda_icon_id(AgendaIcon icon);   // "ster", "gym", ...
AgendaIcon agenda_icon_from_id(const char *id);  // unknown ids give Ster

constexpr int kAgendaDays = 14;
constexpr int kAgendaEvents = 4;

struct AgendaEvent {
  char title[52];   // UTF-8, at most 24 characters from the service; cut to fit
  int16_t minute;   // start, minutes after midnight; -1 = all day
  AgendaIcon icon;
};

struct AgendaDay {
  uint8_t count;
  AgendaEvent events[kAgendaEvents];
};

struct Agenda {
  int32_t start;  // days since 1970-01-01 of the first day, a Monday
  AgendaDay days[kAgendaDays];
};

// The body of GET /api/agenda. False unless "start" is a date and "days" holds kAgendaDays consecutive days from it.
bool parse_agenda(const char *json, size_t len, Agenda &out);

}  // namespace sticky
