// The homelab drawing service's JSON (docs/spec.md, "Homelab drawing service API") and the WAV the device posts.
// Pure C++: host-tested in firmware/test.
#pragma once

#include <cstddef>
#include <cstdint>

namespace sticky {

enum class DrawingStatus : uint8_t { Pending, Done, Failed };

struct DrawingInfo {
  char id[48];
  DrawingStatus status;
  char prompt[200];  // UTF-8, cut to fit
  char error[24];    // "not_understood", "rejected", "failed" or empty
};

// The body of POST /api/drawings (202) or GET /api/drawings/{id}. False if id or a known status is missing.
bool parse_drawing(const char *json, size_t len, DrawingInfo &out);

// The body of GET /api/drawings: fills at most max entries, newest first. Returns the count, or -1 on bad JSON.
int parse_drawing_list(const char *json, size_t len, DrawingInfo *out, int max);

// A 44-byte RIFF/WAVE header for 16-bit mono PCM.
constexpr size_t kWavHeaderBytes = 44;
void wav_header(uint8_t *out, uint32_t sample_rate, uint32_t sample_count);

}  // namespace sticky
