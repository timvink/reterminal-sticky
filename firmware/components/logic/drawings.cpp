#include "drawings.h"

#include <cstring>

#include "cJSON.h"

namespace sticky {

namespace {

// Copies a JSON string member into out, cut at a UTF-8 character boundary. Empty if missing or not a string.
void copy_string(const cJSON *object, const char *name, char *out, size_t size) {
  const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
  const char *s = cJSON_IsString(item) ? item->valuestring : "";
  size_t n = std::strlen(s);
  if (n >= size) {
    n = size - 1;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) n--;
  }
  std::memcpy(out, s, n);
  out[n] = '\0';
}

bool parse_object(const cJSON *object, DrawingInfo &out) {
  const cJSON *id = cJSON_GetObjectItemCaseSensitive(object, "id");
  const cJSON *status = cJSON_GetObjectItemCaseSensitive(object, "status");
  if (!cJSON_IsString(id) || id->valuestring[0] == '\0' || std::strlen(id->valuestring) >= sizeof out.id ||
      !cJSON_IsString(status))
    return false;
  if (std::strcmp(status->valuestring, "pending") == 0) out.status = DrawingStatus::Pending;
  else if (std::strcmp(status->valuestring, "done") == 0) out.status = DrawingStatus::Done;
  else if (std::strcmp(status->valuestring, "failed") == 0) out.status = DrawingStatus::Failed;
  else return false;
  std::strcpy(out.id, id->valuestring);
  copy_string(object, "prompt", out.prompt, sizeof out.prompt);
  copy_string(object, "error", out.error, sizeof out.error);
  return true;
}

void put32(uint8_t *p, uint32_t v) {
  for (int i = 0; i < 4; i++) p[i] = static_cast<uint8_t>(v >> (8 * i));
}

void put16(uint8_t *p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
}

}  // namespace

bool parse_drawing(const char *json, size_t len, DrawingInfo &out) {
  cJSON *root = cJSON_ParseWithLength(json, len);
  const bool ok = cJSON_IsObject(root) && parse_object(root, out);
  cJSON_Delete(root);
  return ok;
}

int parse_drawing_list(const char *json, size_t len, DrawingInfo *out, int max) {
  cJSON *root = cJSON_ParseWithLength(json, len);
  const cJSON *list = cJSON_GetObjectItemCaseSensitive(root, "drawings");
  int count = -1;
  if (cJSON_IsArray(list)) {
    count = 0;
    const cJSON *item;
    cJSON_ArrayForEach(item, list) {
      if (count == max) break;
      if (cJSON_IsObject(item) && parse_object(item, out[count])) count++;
    }
  }
  cJSON_Delete(root);
  return count;
}

void wav_header(uint8_t *out, uint32_t sample_rate, uint32_t sample_count) {
  const uint32_t data_bytes = sample_count * 2;
  std::memcpy(out, "RIFF", 4);
  put32(out + 4, 36 + data_bytes);
  std::memcpy(out + 8, "WAVEfmt ", 8);
  put32(out + 16, 16);              // fmt chunk size
  put16(out + 20, 1);               // PCM
  put16(out + 22, 1);               // mono
  put32(out + 24, sample_rate);
  put32(out + 28, sample_rate * 2); // byte rate
  put16(out + 32, 2);               // block align
  put16(out + 34, 16);              // bits per sample
  std::memcpy(out + 36, "data", 4);
  put32(out + 40, data_bytes);
}

}  // namespace sticky
