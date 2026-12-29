#include <string>

#include "agenda.h"
#include "check.h"
#include "civil.h"

using namespace sticky;

namespace {

// 14 days from Monday 2026-12-28; `extra` is spliced into the first day's events.
std::string agenda_json(const std::string &first_events, int day_count = 14, const char *start = "2026-12-28") {
  std::string s = std::string(R"({"start":")") + start + R"(","days":[)";
  for (int i = 0; i < day_count; i++) {
    char date[16];
    const int day = 28 + i;
    if (day <= 31) std::snprintf(date, sizeof date, "2026-12-%02d", day);
    else std::snprintf(date, sizeof date, "2027-01-%02d", day - 31);
    s += std::string(i ? "," : "") + R"({"date":")" + date + R"(","events":[)" + (i ? "" : first_events) + "]}";
  }
  return s + "]}";
}

}  // namespace

TEST(parses_agenda) {
  const std::string json = agenda_json(
      R"({"title":"Kerstvakantie","icon":"vakantie","time":null},)"
      R"({"title":"Noam gym","icon":"gym","time":null},)"
      R"({"title":"Tandarts Zoë","icon":"dokter","time":"08:30"},)"
      R"({"title":"Vreemd","icon":"raket","time":"25:00"},)"
      R"({"title":"Vijf","icon":"ster","time":null},)"
      R"({"title":"Zes","icon":"ster","time":null},)"
      R"({"title":"Te veel","icon":"ster","time":null})");
  Agenda a;
  CHECK(parse_agenda(json.data(), json.size(), a));
  CHECK_EQ(a.start, days_from_civil(2026, 12, 28));
  const AgendaDay &d = a.days[0];
  CHECK_EQ(d.count, kAgendaEvents);  // the seventh is dropped
  CHECK_STR(d.events[5].title, "Zes");
  CHECK_STR(d.events[0].title, "Kerstvakantie");
  CHECK(d.events[0].icon == AgendaIcon::Vakantie);
  CHECK_EQ(d.events[0].minute, -1);
  CHECK_STR(d.events[2].title, "Tandarts Zoë");
  CHECK_EQ(d.events[2].minute, 8 * 60 + 30);
  CHECK(d.events[3].icon == AgendaIcon::Ster);  // unknown icon
  CHECK_EQ(d.events[3].minute, -1);             // a bad time is all day
  CHECK_EQ(a.days[13].count, 0);
}

TEST(rejects_bad_agenda) {
  Agenda a;
  const std::string bad[] = {
      agenda_json("", 13),                // too few days
      agenda_json("", 14, "2026-12-27"),  // days not from start
      agenda_json("", 14, "28-12-2026"),
      agenda_json(R"({"title":)"),        // broken JSON
      R"({"days":[]})",
  };
  for (const std::string &s : bad) CHECK(!parse_agenda(s.data(), s.size(), a));
}

TEST(agenda_titles_are_cut_at_characters) {
  std::string title(50, 'a');
  title += "ëëë";  // 2 bytes each: only whole characters fit the 52-byte field
  const std::string json = agenda_json(R"({"title":")" + title + R"(","icon":"hart","time":null},{"title":"","icon":"ster"})");
  Agenda a;
  CHECK(parse_agenda(json.data(), json.size(), a));
  CHECK_EQ(a.days[0].count, 1);  // an empty title is skipped
  CHECK_EQ(std::string(a.days[0].events[0].title).size(), 50);
}

TEST(agenda_icon_ids) {
  for (int i = 0; i < kAgendaIconCount; i++) CHECK(agenda_icon_from_id(agenda_icon_id(AgendaIcon(i))) == AgendaIcon(i));
  CHECK_STR(agenda_icon_id(AgendaIcon::OudEnNieuw), "oud_en_nieuw");
  CHECK(agenda_icon_from_id(nullptr) == AgendaIcon::Ster);
}

TEST(civil_days_round_trip) {
  for (int64_t z = days_from_civil(2026, 12, 20); z < days_from_civil(2028, 3, 10); z++) {
    int y, m, d;
    civil_from_days(z, y, m, d);
    CHECK_EQ(days_from_civil(y, m, d), z);
  }
  CHECK_EQ(weekday_from_days(days_from_civil(2026, 12, 28)), 1);  // a Monday
  CHECK_EQ(weekday_from_days(days_from_civil(2027, 1, 3)), 0);
}
