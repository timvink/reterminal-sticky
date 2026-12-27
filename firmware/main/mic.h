// The PDM microphone: records 16 kHz, 16-bit mono into PSRAM, in the background, as a WAV file.
#pragma once

#include <cstddef>
#include <cstdint>

#include "esp_err.h"

namespace mic {

constexpr int kSampleRate = 16000;
constexpr int kMaxSeconds = 30;  // a 960,044-byte WAV

esp_err_t init();
// Powers the microphone and starts recording; it stops by itself when the AI button is released or after kMaxSeconds.
bool start();
// True while recording.
bool recording();
// Stops and returns the WAV (valid until the next start()). seconds: the length recorded.
const uint8_t *stop(size_t &wav_bytes, float &seconds);

}  // namespace mic
