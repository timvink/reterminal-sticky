#include "mic.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "board.h"
#include "driver/i2s_pdm.h"
#include "drawings.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace mic {
namespace {

constexpr char kTag[] = "mic";
constexpr size_t kMaxSamples = size_t(kSampleRate) * kMaxSeconds;
constexpr size_t kSkipSamples = kSampleRate / 10;  // the first 100 ms: power-up click and filter settling

i2s_chan_handle_t s_rx = nullptr;
uint8_t *s_wav = nullptr;  // header, then samples
size_t s_samples = 0;
volatile bool s_recording = false;
TaskHandle_t s_task = nullptr;

int16_t *samples() { return reinterpret_cast<int16_t *>(s_wav + sticky::kWavHeaderBytes); }

// Records until the AI button has been up for two chunks (64 ms, past its bounce), kMaxSeconds or stop(). Watching
// the button here ends the recording on time even while the main loop waits for a screen refresh.
void record_task(void *) {
  size_t skipped = 0;
  int16_t chunk[512];
  for (int released = 0; s_recording && s_samples < kMaxSamples && released < 2;) {
    released = gpio_get_level(pin::kButtonAi) != 0 ? released + 1 : 0;
    size_t got = 0;
    if (i2s_channel_read(s_rx, chunk, sizeof chunk, &got, 200) != ESP_OK) continue;
    size_t n = got / 2, from = 0;
    if (skipped < kSkipSamples) {
      from = std::min(n, kSkipSamples - skipped);
      skipped += from;
    }
    for (size_t i = from; i < n && s_samples < kMaxSamples; ++i) samples()[s_samples++] = chunk[i];
  }
  s_recording = false;
  s_task = nullptr;
  vTaskDelete(nullptr);
}

float dbfs(float peak) { return peak > 0 ? 20.0f * log10f(peak / 32768.0f) : -120.0f; }

// Removes the DC offset and logs the levels, so the service's silence cut-off (about -50 dBFS peak) can be tuned.
// No gain: it would lift room noise over that cut-off.
void condition() {
  int16_t *s = samples();
  double mean = 0;
  for (size_t i = 0; i < s_samples; ++i) mean += s[i];
  mean = s_samples ? mean / s_samples : 0;
  float peak = 0;
  double energy = 0;
  for (size_t i = 0; i < s_samples; ++i) {
    const float v = float(s[i] - mean);
    peak = std::max(peak, fabsf(v));
    energy += double(v) * v;
  }
  const float rms = s_samples ? float(sqrt(energy / s_samples)) : 0;
  for (size_t i = 0; i < s_samples; ++i) s[i] = int16_t(std::clamp(float(s[i] - mean), -32768.0f, 32767.0f));
  ESP_LOGI(kTag, "Recorded %.1f s: peak %.1f dBFS, rms %.1f dBFS, dc offset %.0f", float(s_samples) / kSampleRate,
           dbfs(peak), dbfs(rms), mean);
}

}  // namespace

esp_err_t init() {
  gpio_set_level(pin::kMicPower, 0);
  i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  ESP_RETURN_ON_ERROR(i2s_new_channel(&chan, nullptr, &s_rx), kTag, "channel");
  i2s_pdm_rx_config_t pdm = {
      .clk_cfg = I2S_PDM_RX_CLK_DEFAULT_CONFIG(kSampleRate),
      .slot_cfg = I2S_PDM_RX_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
      .gpio_cfg = {.clk = pin::kMicClk, .din = pin::kMicData, .invert_flags = {.clk_inv = false}},
  };
  ESP_RETURN_ON_ERROR(i2s_channel_init_pdm_rx_mode(s_rx, &pdm), kTag, "pdm");
  s_wav = static_cast<uint8_t *>(heap_caps_malloc(sticky::kWavHeaderBytes + kMaxSamples * 2, MALLOC_CAP_SPIRAM));
  return s_wav != nullptr ? ESP_OK : ESP_ERR_NO_MEM;
}

bool start() {
  if (s_rx == nullptr || s_recording) return false;
  gpio_set_level(pin::kMicPower, 1);
  vTaskDelay(pdMS_TO_TICKS(20));
  if (i2s_channel_enable(s_rx) != ESP_OK) return false;
  s_samples = 0;
  s_recording = true;
  xTaskCreate(record_task, "mic", 4096, nullptr, 10, &s_task);
  return true;
}

const uint8_t *stop(size_t &wav_bytes, float &seconds) {
  s_recording = false;
  while (s_task != nullptr) vTaskDelay(pdMS_TO_TICKS(5));
  i2s_channel_disable(s_rx);
  gpio_set_level(pin::kMicPower, 0);
  condition();
  sticky::wav_header(s_wav, kSampleRate, uint32_t(s_samples));
  wav_bytes = sticky::kWavHeaderBytes + s_samples * 2;
  seconds = float(s_samples) / kSampleRate;
  return s_wav;
}

bool recording() { return s_recording; }

}  // namespace mic
