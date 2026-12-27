#include <cstring>

#include "check.h"
#include "drawings.h"

using namespace sticky;

TEST(parses_drawing_status) {
  DrawingInfo d;
  const char posted[] = R"({"id": "a1b2", "status": "pending"})";
  CHECK(parse_drawing(posted, sizeof posted - 1, d));
  CHECK_STR(d.id, "a1b2");
  CHECK(d.status == DrawingStatus::Pending);
  CHECK_STR(d.prompt, "");
  CHECK_STR(d.error, "");
  const char done[] = R"({"id":"x","status":"done","prompt":"een draak op een fiets","error":null})";
  CHECK(parse_drawing(done, sizeof done - 1, d));
  CHECK(d.status == DrawingStatus::Done);
  CHECK_STR(d.prompt, "een draak op een fiets");
  CHECK_STR(d.error, "");
  const char failed[] = R"({"id":"x","status":"failed","prompt":"","error":"not_understood"})";
  CHECK(parse_drawing(failed, sizeof failed - 1, d));
  CHECK(d.status == DrawingStatus::Failed);
  CHECK_STR(d.error, "not_understood");
}

TEST(rejects_bad_drawing_status) {
  DrawingInfo d;
  const char *bad[] = {R"({"status":"done"})", R"({"id":"x"})", R"({"id":"x","status":"weird"})",
                       R"({"id":"","status":"done"})", R"(["id"])", "{"};
  for (const char *json : bad) CHECK(!parse_drawing(json, std::strlen(json), d));
}

TEST(cuts_long_prompt_at_character_boundary) {
  char json[600];
  std::strcpy(json, R"({"id":"x","status":"done","prompt":")");
  for (int i = 0; i < 150; i++) std::strcat(json, "\xC3\xA9");  // 300 bytes of é
  std::strcat(json, R"("})");
  DrawingInfo d;
  CHECK(parse_drawing(json, std::strlen(json), d));
  CHECK_EQ(std::strlen(d.prompt), sizeof d.prompt - 2);  // 199 bytes would split a character
  CHECK_EQ(std::strlen(d.prompt) % 2, 0);
}

TEST(parses_drawing_list) {
  const char json[] = R"({"drawings":[)"
                      R"({"id":"n3","status":"done","prompt":"een kat","created":"2026-12-27T14:00:00Z"},)"
                      R"({"id":"n2","status":"failed","prompt":"","created":"2026-12-27T13:00:00Z"},)"
                      R"({"broken":true},)"
                      R"({"id":"n1","status":"done","prompt":"een boot","created":"2026-12-27T12:00:00Z"}]})";
  DrawingInfo list[10];
  CHECK_EQ(parse_drawing_list(json, sizeof json - 1, list, 10), 3);
  CHECK_STR(list[0].id, "n3");
  CHECK_STR(list[0].prompt, "een kat");
  CHECK(list[1].status == DrawingStatus::Failed);
  CHECK_STR(list[2].id, "n1");
  CHECK_EQ(parse_drawing_list(json, sizeof json - 1, list, 2), 2);
  CHECK_EQ(parse_drawing_list(R"({"drawings":[]})", 15, list, 10), 0);
  CHECK_EQ(parse_drawing_list(R"({"other":[]})", 12, list, 10), -1);
  CHECK_EQ(parse_drawing_list("nope", 4, list, 10), -1);
}

TEST(wav_header_bytes) {
  uint8_t h[kWavHeaderBytes];
  wav_header(h, 16000, 160000);  // 10 s
  const uint8_t expected[44] = {
      'R', 'I', 'F', 'F', 0x24, 0xE2, 0x04, 0x00, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ',
      16, 0, 0, 0, 1, 0, 1, 0, 0x80, 0x3E, 0, 0, 0x00, 0x7D, 0, 0,
      2, 0, 16, 0, 'd', 'a', 't', 'a', 0x00, 0xE2, 0x04, 0x00,
  };
  CHECK(std::memcmp(h, expected, sizeof expected) == 0);
}
