// The last 10 drawings in the "drawings" flash partition, so they can be browsed without Wi-Fi.
#pragma once

#include <cstdint>

#include "esp_err.h"

namespace store {

constexpr int kSlots = 10;
constexpr int kFrameBytes = 96000;  // 800x480 at 2 bpp, the service's .raw format

struct Entry {
  char id[48];
  char prompt[200];
};

esp_err_t init();
int count();
// i = 0 is the newest.
bool entry(int i, Entry &out);
bool load(int i, uint8_t *frame);
bool has(const char *id);
// Stores a drawing as the newest, over the oldest slot.
esp_err_t add(const char *id, const char *prompt, const uint8_t *frame);

}  // namespace store
