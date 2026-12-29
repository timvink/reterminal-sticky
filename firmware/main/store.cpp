#include "store.h"

#include <utility>
#include <cstring>

#include "esp_check.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "nvs.h"

namespace store {
namespace {

constexpr char kTag[] = "store";
constexpr uint32_t kMagic = 0x57415244;  // "DRAW"
constexpr size_t kSlotBytes = 24 * 4096;  // the frame, then the header; written header last, so it marks a complete slot

struct Header {
  uint32_t magic;
  uint32_t seq;  // higher = newer
  Entry entry;
};
static_assert(kFrameBytes + sizeof(Header) <= kSlotBytes);

const esp_partition_t *s_part = nullptr;
Header s_headers[kSlots];
int s_order[kSlots];  // slot numbers, newest first
int s_count = 0;
sticky::Agenda s_agenda;
bool s_has_agenda = false;

void index() {
  s_count = 0;
  for (int i = 0; i < kSlots; ++i) {
    if (esp_partition_read(s_part, i * kSlotBytes + kFrameBytes, &s_headers[i], sizeof(Header)) != ESP_OK ||
        s_headers[i].magic != kMagic)
      s_headers[i].magic = 0;
    else
      s_order[s_count++] = i;
  }
  for (int i = 1; i < s_count; ++i)  // newest first
    for (int j = i; j > 0 && s_headers[s_order[j]].seq > s_headers[s_order[j - 1]].seq; --j)
      std::swap(s_order[j], s_order[j - 1]);
}

}  // namespace

esp_err_t init() {
  s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "drawings");
  ESP_RETURN_ON_FALSE(s_part != nullptr && s_part->size >= kSlots * kSlotBytes, ESP_ERR_NOT_FOUND, kTag,
                      "no drawings partition");
  index();
  nvs_handle_t nvs;
  size_t len = sizeof s_agenda;
  if (nvs_open("agenda", NVS_READONLY, &nvs) == ESP_OK) {
    s_has_agenda = nvs_get_blob(nvs, "last", &s_agenda, &len) == ESP_OK && len == sizeof s_agenda;
    nvs_close(nvs);
  }
  ESP_LOGI(kTag, "%d drawings, %s agenda", s_count, s_has_agenda ? "an" : "no");
  return ESP_OK;
}

int count() { return s_count; }

bool entry(int i, Entry &out) {
  if (i < 0 || i >= s_count) return false;
  out = s_headers[s_order[i]].entry;
  return true;
}

bool load(int i, uint8_t *frame) {
  return i >= 0 && i < s_count && esp_partition_read(s_part, s_order[i] * kSlotBytes, frame, kFrameBytes) == ESP_OK;
}

bool has(const char *id) {
  for (int i = 0; i < s_count; ++i)
    if (strcmp(s_headers[s_order[i]].entry.id, id) == 0) return true;
  return false;
}

esp_err_t add(const char *id, const char *prompt, const uint8_t *frame) {
  int slot = 0;
  uint32_t seq = 1;
  if (s_count > 0) seq = s_headers[s_order[0]].seq + 1;
  if (s_count < kSlots) {
    while (s_headers[slot].magic == kMagic) ++slot;
  } else {
    slot = s_order[s_count - 1];
  }
  Header h = {kMagic, seq, {}};
  strlcpy(h.entry.id, id, sizeof h.entry.id);
  strlcpy(h.entry.prompt, prompt != nullptr ? prompt : "", sizeof h.entry.prompt);
  const size_t base = slot * kSlotBytes;
  ESP_RETURN_ON_ERROR(esp_partition_erase_range(s_part, base, kSlotBytes), kTag, "erase");
  ESP_RETURN_ON_ERROR(esp_partition_write(s_part, base, frame, kFrameBytes), kTag, "frame");
  ESP_RETURN_ON_ERROR(esp_partition_write(s_part, base + kFrameBytes, &h, sizeof h), kTag, "header");
  index();
  ESP_LOGI(kTag, "Stored %s in slot %d", id, slot);
  return ESP_OK;
}

const sticky::Agenda *agenda() { return s_has_agenda ? &s_agenda : nullptr; }

bool save_agenda(const sticky::Agenda &a) {
  if (s_has_agenda && memcmp(&a, &s_agenda, sizeof a) == 0) return false;
  // Used only once saved: after deep sleep the agenda comes from NVS, and the frame on the panel must match it.
  nvs_handle_t nvs;
  if (nvs_open("agenda", NVS_READWRITE, &nvs) != ESP_OK) return false;
  const bool saved = nvs_set_blob(nvs, "last", &a, sizeof a) == ESP_OK && nvs_commit(nvs) == ESP_OK;
  nvs_close(nvs);
  if (!saved) {
    ESP_LOGW(kTag, "Could not save the agenda");
    return false;
  }
  s_agenda = a;
  s_has_agenda = true;
  return true;
}

}  // namespace store
