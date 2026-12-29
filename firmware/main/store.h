// What is kept in flash: the last 10 drawings in the "drawings" partition, so they can be browsed without Wi-Fi, and
// the last good agenda in NVS, so it shows when the homelab can't be reached.
#pragma once

#include <cstdint>

#include "agenda.h"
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

// The last agenda saved, or nullptr if there is none.
const sticky::Agenda *agenda();
// Saves it unless it is the same as the one kept. Returns whether it changed: false also when it could not be saved,
// and then the old one stays in use.
bool save_agenda(const sticky::Agenda &a);

}  // namespace store
