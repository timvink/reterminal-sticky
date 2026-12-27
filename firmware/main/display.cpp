// Command sequences from Seeed's seeed_epaper component (driver/ssd1677.c, driver/ssd2677.c, MIT), see
// components/README.md. Orientation: the panel's native rows are the canvas mirrored left to right, as in ESPHome's
// seeed-reterminal-sticky model, which shows the right way up on this device.
#include "display.h"

#include <cstring>
#include <initializer_list>
#include <utility>

#include "board.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "orientation.h"

namespace display {
namespace {

constexpr char kTag[] = "display";
constexpr int kW = 800, kH = 480;
constexpr int kMonoRow = kW / 8, kGrayRow = kW / 4;
constexpr size_t kChunk = 4000;

RTC_DATA_ATTR Controller s_controller = Controller::Unknown;
spi_device_handle_t s_spi = nullptr;
bool s_powered = false;
uint8_t *s_dma = nullptr;  // internal, DMA-capable staging buffer
int s_temperature = 20;

// --- SPI -------------------------------------------------------------------------------------------------------

esp_err_t send(bool data, const uint8_t *bytes, size_t len) {
  gpio_set_level(pin::kEpdDc, data ? 1 : 0);
  while (len > 0) {
    const size_t n = len < kChunk ? len : kChunk;
    memcpy(s_dma, bytes, n);
    spi_transaction_t t = {};
    t.length = n * 8;
    t.tx_buffer = s_dma;
    ESP_RETURN_ON_ERROR(spi_device_polling_transmit(s_spi, &t), kTag, "spi");
    bytes += n;
    len -= n;
  }
  return ESP_OK;
}

esp_err_t command(uint8_t cmd) { return send(false, &cmd, 1); }

esp_err_t command(uint8_t cmd, std::initializer_list<uint8_t> data) {
  ESP_RETURN_ON_ERROR(command(cmd), kTag, "cmd 0x%02x", cmd);
  return send(true, data.begin(), data.size());
}

esp_err_t read_byte(uint8_t &out) {
  gpio_set_level(pin::kEpdDc, 1);
  spi_transaction_t t = {};
  t.flags = SPI_TRANS_USE_RXDATA;
  t.rxlength = 8;
  ESP_RETURN_ON_ERROR(spi_device_polling_transmit(s_spi, &t), kTag, "spi read");
  out = t.rx_data[0];
  return ESP_OK;
}

// BUSY is high while busy on the SSD1677 and low while busy on the SSD2677.
esp_err_t wait_idle(int timeout_ms) {
  const int busy = s_controller == Controller::Ssd2677 ? 0 : 1;
  const int64_t end = esp_timer_get_time() + int64_t(timeout_ms) * 1000;
  while (gpio_get_level(pin::kEpdBusy) == busy) {
    if (esp_timer_get_time() > end) {
      ESP_LOGE(kTag, "Busy timeout");
      return ESP_ERR_TIMEOUT;
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  return ESP_OK;
}

void hardware_reset(int low_ms, int high_ms) {
  gpio_set_level(pin::kEpdReset, 0);
  vTaskDelay(pdMS_TO_TICKS(low_ms));
  gpio_set_level(pin::kEpdReset, 1);
  vTaskDelay(pdMS_TO_TICKS(high_ms));
}

// --- Frame layout ----------------------------------------------------------------------------------------------

uint8_t reverse_bits(uint8_t b) {
  b = (b & 0xF0) >> 4 | (b & 0x0F) << 4;
  b = (b & 0xCC) >> 2 | (b & 0x33) << 2;
  return (b & 0xAA) >> 1 | (b & 0x55) << 1;
}

uint8_t reverse_pairs(uint8_t b) {
  b = (b & 0xF0) >> 4 | (b & 0x0F) << 4;
  return (b & 0xCC) >> 2 | (b & 0x33) << 2;
}

// Native row y of a 1-bpp frame.
void mono_row(const uint8_t *frame, int y, uint8_t *out) {
  const uint8_t *src = frame + size_t(orientation::kFlipY ? kH - 1 - y : y) * kMonoRow;
  for (int i = 0; i < kMonoRow; ++i)
    out[i] = orientation::kFlipX ? reverse_bits(src[kMonoRow - 1 - i]) : src[i];
}

// Native row y of a 2-bpp frame.
void gray_row(const uint8_t *frame, int y, uint8_t *out) {
  const uint8_t *src = frame + size_t(orientation::kFlipY ? kH - 1 - y : y) * kGrayRow;
  for (int i = 0; i < kGrayRow; ++i)
    out[i] = orientation::kFlipX ? reverse_pairs(src[kGrayRow - 1 - i]) : src[i];
}

// One bit of every pixel of a 2-bpp row (bit 1 = high), as a 1-bpp row.
void gray_plane(const uint8_t *gray, int bit, uint8_t *out) {
  for (int i = 0; i < kMonoRow; ++i) {
    uint8_t v = 0;
    for (int j = 0; j < 8; ++j) {
      const uint8_t px = gray[2 * i + j / 4] >> (6 - 2 * (j % 4));
      v = uint8_t(v << 1 | (px >> bit & 1));
    }
    out[i] = v;
  }
}

// Spreads the 8 bits of b over the 16 bits of out[0..1], 2 per pixel: (hi bit << 1) | lo bit.
void interleave(uint8_t hi, uint8_t lo, uint8_t *out) {
  uint16_t v = 0;
  for (int j = 0; j < 8; ++j) v = uint16_t(v << 2 | (hi >> (7 - j) & 1) << 1 | (lo >> (7 - j) & 1));
  out[0] = uint8_t(v >> 8);
  out[1] = uint8_t(v);
}

// Streams 480 native rows built by `row` (len bytes each) after a data command.
template <typename F>
esp_err_t stream(uint8_t cmd, size_t len, F row) {
  ESP_RETURN_ON_ERROR(command(cmd), kTag, "stream cmd");
  uint8_t buf[kGrayRow];
  for (int y = 0; y < kH; ++y) {
    row(y, buf);
    ESP_RETURN_ON_ERROR(send(true, buf, len), kTag, "stream row");
  }
  return ESP_OK;
}

// --- SSD1677 ---------------------------------------------------------------------------------------------------

enum class Mode { Full, Partial, Gray4 };

esp_err_t ssd1677_init(Mode mode) {
  hardware_reset(10, 10);
  ESP_RETURN_ON_ERROR(wait_idle(1000), kTag, "reset");
  if (mode != Mode::Partial) {
    ESP_RETURN_ON_ERROR(command(0x12), kTag, "soft reset");
    ESP_RETURN_ON_ERROR(wait_idle(1000), kTag, "soft reset");
  }
  const uint8_t border = mode == Mode::Gray4 ? 0x00 : mode == Mode::Partial ? 0x80 : 0x01;
  ESP_RETURN_ON_ERROR(command(0x18, {0x80}), kTag, "temperature sensor");
  ESP_RETURN_ON_ERROR(command(0x3C, {border}), kTag, "border");
  ESP_RETURN_ON_ERROR(command(0x0C, {0xAE, 0xC7, 0xC3, 0xC0, 0x80}), kTag, "soft start");
  ESP_RETURN_ON_ERROR(command(0x01, {(kH - 1) & 0xFF, (kH - 1) >> 8, 0x02}), kTag, "driver output");
  ESP_RETURN_ON_ERROR(command(0x11, {0x03}), kTag, "data entry");  // x and y increment
  ESP_RETURN_ON_ERROR(command(0x44, {0x00, 0x00, (kW - 1) & 0xFF, (kW - 1) >> 8}), kTag, "ram x");
  ESP_RETURN_ON_ERROR(command(0x45, {0x00, 0x00, (kH - 1) & 0xFF, (kH - 1) >> 8}), kTag, "ram y");
  ESP_RETURN_ON_ERROR(command(0x4E, {0x00, 0x00}), kTag, "cursor x");
  ESP_RETURN_ON_ERROR(command(0x4F, {0x00, 0x00}), kTag, "cursor y");
  return wait_idle(1000);
}

esp_err_t ssd1677_finish(Mode mode) {
  if (mode == Mode::Gray4) {
    ESP_RETURN_ON_ERROR(command(0x1A, {0x67, 0x00}), kTag, "gray4 temperature");  // selects the OTP 4-grey waveform
    ESP_RETURN_ON_ERROR(command(0x22, {0xD7}), kTag, "update control");
  } else if (mode == Mode::Partial) {
    ESP_RETURN_ON_ERROR(command(0x21, {0x00, 0x00}), kTag, "update control 1");
    ESP_RETURN_ON_ERROR(command(0x22, {0xFF}), kTag, "update control");  // mode 2 (partial), then power down
  } else {
    ESP_RETURN_ON_ERROR(command(0x22, {0xF7}), kTag, "update control");  // mode 1 (full), then power down
  }
  ESP_RETURN_ON_ERROR(command(0x20), kTag, "activate");
  ESP_RETURN_ON_ERROR(wait_idle(10000), kTag, "refresh");
  return command(0x10, {0x03});  // deep sleep
}

esp_err_t ssd1677_gray4(const uint8_t *frame) {
  ESP_RETURN_ON_ERROR(ssd1677_init(Mode::Gray4), kTag, "init");
  // The OTP grey waveform takes inverted data: the high bit of each level in 0x24, the low bit in 0x26.
  for (const auto &[cmd, bit] : {std::pair<uint8_t, int>{0x24, 1}, {0x26, 0}}) {
    ESP_RETURN_ON_ERROR(stream(cmd, kMonoRow,
                               [&](int y, uint8_t *out) {
                                 uint8_t gray[kGrayRow];
                                 gray_row(frame, y, gray);
                                 gray_plane(gray, bit, out);
                                 for (int i = 0; i < kMonoRow; ++i) out[i] = uint8_t(~out[i]);
                               }),
                        kTag, "plane");
  }
  return ssd1677_finish(Mode::Gray4);
}

esp_err_t ssd1677_mono(const uint8_t *mono, const uint8_t *previous) {
  const Mode mode = previous ? Mode::Partial : Mode::Full;
  ESP_RETURN_ON_ERROR(ssd1677_init(mode), kTag, "init");
  // 0x26 holds what the panel shows (a partial refresh drives only the differences), 0x24 the new frame.
  const uint8_t *old = previous ? previous : mono;
  ESP_RETURN_ON_ERROR(stream(0x26, kMonoRow, [&](int y, uint8_t *out) { mono_row(old, y, out); }), kTag, "old");
  ESP_RETURN_ON_ERROR(stream(0x24, kMonoRow, [&](int y, uint8_t *out) { mono_row(mono, y, out); }), kTag, "new");
  return ssd1677_finish(mode);
}

// --- SSD2677 ---------------------------------------------------------------------------------------------------

uint8_t waveform(Mode mode, int t) {
  switch (mode) {
    case Mode::Gray4: return t <= 15 ? 0xF1 : 0xFA;
    case Mode::Partial: return t <= 10 ? 0x08 : t <= 20 ? 0x0F : t <= 30 ? 0x19 : 0x23;
    case Mode::Full: break;
  }
  return t <= 10 ? 0xE8 : t <= 20 ? 0xEB : t <= 30 ? 0xEE : 0xF1;
}

esp_err_t ssd2677_init(Mode mode) {
  hardware_reset(20, 10);
  ESP_RETURN_ON_ERROR(wait_idle(1000), kTag, "reset");
  ESP_RETURN_ON_ERROR(command(0x00, {0x2F, 0x0E}), kTag, "panel setting");
  ESP_RETURN_ON_ERROR(wait_idle(1000), kTag, "panel setting");
  ESP_RETURN_ON_ERROR(command(0x06, {0x0F, 0x8B, 0x93, 0xC1}), kTag, "booster");
  ESP_RETURN_ON_ERROR(command(0xE7, {0xC1}), kTag, "e7");
  ESP_RETURN_ON_ERROR(command(0x30, {0x08}), kTag, "pll");
  ESP_RETURN_ON_ERROR(command(0x50, {0x77}), kTag, "cdi");
  ESP_RETURN_ON_ERROR(command(0x62, {0x76, 0x76, 0x76, 0x5A, 0x9D, 0x8A, 0x76, 0x62}), kTag, "timing");
  ESP_RETURN_ON_ERROR(command(0x61, {0x03, 0x20, 0x02, 0xA8}), kTag, "resolution");  // 800 x 680 gates
  ESP_RETURN_ON_ERROR(command(0xE0, {0x10}), kTag, "e0");
  ESP_RETURN_ON_ERROR(command(0x65, {0x00, 0x00, 0x00, 0x00}), kTag, "gate start");
  ESP_RETURN_ON_ERROR(command(0xE9, {0x01}), kTag, "e9");
  ESP_RETURN_ON_ERROR(wait_idle(1000), kTag, "init");
  // The waveform comes from the panel's OTP, chosen by a forced temperature value.
  ESP_RETURN_ON_ERROR(command(0xE0, {0x12}), kTag, "ccset");
  ESP_RETURN_ON_ERROR(command(0xE6, {waveform(mode, s_temperature)}), kTag, "force temperature");
  ESP_RETURN_ON_ERROR(command(0xA5), kTag, "load waveform");
  ESP_RETURN_ON_ERROR(wait_idle(1000), kTag, "load waveform");
  vTaskDelay(pdMS_TO_TICKS(10));
  return ESP_OK;
}

esp_err_t ssd2677_finish() {
  ESP_RETURN_ON_ERROR(command(0x04), kTag, "power on");
  ESP_RETURN_ON_ERROR(wait_idle(1000), kTag, "power on");
  ESP_RETURN_ON_ERROR(command(0x12, {0x00}), kTag, "refresh");
  ESP_RETURN_ON_ERROR(wait_idle(30000), kTag, "refresh");
  ESP_RETURN_ON_ERROR(command(0x02, {0x00}), kTag, "power off");
  ESP_RETURN_ON_ERROR(wait_idle(1000), kTag, "power off");
  return command(0x07, {0xA5});  // deep sleep
}

// One stream of 2 bits per pixel through DTM1: the grey level for a 4-grey refresh, (old << 1) | new otherwise.
esp_err_t ssd2677_gray4(const uint8_t *frame) {
  ESP_RETURN_ON_ERROR(ssd2677_init(Mode::Gray4), kTag, "init");
  ESP_RETURN_ON_ERROR(stream(0x10, kGrayRow, [&](int y, uint8_t *out) { gray_row(frame, y, out); }), kTag, "data");
  return ssd2677_finish();
}

esp_err_t ssd2677_mono(const uint8_t *mono, const uint8_t *previous) {
  ESP_RETURN_ON_ERROR(ssd2677_init(previous ? Mode::Partial : Mode::Full), kTag, "init");
  const uint8_t *old = previous ? previous : mono;
  ESP_RETURN_ON_ERROR(stream(0x10, kGrayRow,
                             [&](int y, uint8_t *out) {
                               uint8_t o[kMonoRow], n[kMonoRow];
                               mono_row(old, y, o);
                               mono_row(mono, y, n);
                               for (int i = 0; i < kMonoRow; ++i) interleave(o[i], n[i], out + 2 * i);
                             }),
                      kTag, "data");
  return ssd2677_finish();
}

esp_err_t detect() {
  // Out of reset the SSD2677 answers 0x07 to command 0x70; the SSD1677 doesn't.
  s_controller = Controller::Ssd2677;  // its reset timing and busy polarity for the probe
  hardware_reset(20, 10);
  // ESPHome tells them apart by BUSY instead: 10 ms after reset the SSD2677 holds it high, the SSD1677 low.
  const int busy = gpio_get_level(pin::kEpdBusy);
  uint8_t id = 0;
  ESP_RETURN_ON_ERROR(command(0x70), kTag, "probe");
  ESP_RETURN_ON_ERROR(read_byte(id), kTag, "probe");
  s_controller = id == 0x07 ? Controller::Ssd2677 : Controller::Ssd1677;
  ESP_LOGI(kTag, "Panel controller: %s (id 0x%02x, busy %d after reset)", controller_name(), id, busy);
  return ESP_OK;
}

// The panel's rail draws about 21 mA even while the controller is in deep sleep (docs/power.md), so it is on only
// for a refresh. While it is off every line to the panel is low, so none feeds the controller through its protection
// diodes; that is why the SPI bus is set up and freed with the rail.
esp_err_t power(bool on) {
  if (on == s_powered) return ESP_OK;
  if (on) {
    gpio_set_level(pin::kEpdPower, 1);
    vTaskDelay(pdMS_TO_TICKS(100));  // as Seeed's drivers
    spi_bus_config_t bus = {};
    bus.mosi_io_num = pin::kEpdMosi;
    bus.miso_io_num = pin::kEpdMiso;
    bus.sclk_io_num = pin::kEpdClk;
    // Unused data pins must be -1: 0 would take GPIO0, the sensor bus clock.
    bus.quadwp_io_num = bus.quadhd_io_num = -1;
    bus.data4_io_num = bus.data5_io_num = bus.data6_io_num = bus.data7_io_num = -1;
    bus.max_transfer_sz = kChunk;
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO), kTag, "spi bus");
    spi_device_interface_config_t dev = {};
    dev.clock_speed_hz = 10 * 1000 * 1000;
    dev.spics_io_num = pin::kEpdCs;
    // The controllers answer reads on the data line (3-wire), as Seeed's driver reads them.
    dev.flags = SPI_DEVICE_HALFDUPLEX | SPI_DEVICE_3WIRE;
    dev.queue_size = 1;
    ESP_RETURN_ON_ERROR(spi_bus_add_device(SPI2_HOST, &dev, &s_spi), kTag, "spi device");
  } else {
    if (s_spi != nullptr) {
      spi_bus_remove_device(s_spi);
      spi_bus_free(SPI2_HOST);
      s_spi = nullptr;
    }
    gpio_config_t low = {};
    low.pin_bit_mask = (1ULL << pin::kEpdCs) | (1ULL << pin::kEpdClk) | (1ULL << pin::kEpdMosi) |
                       (1ULL << pin::kEpdMiso) | (1ULL << pin::kEpdDc) | (1ULL << pin::kEpdReset);
    low.mode = GPIO_MODE_OUTPUT;
    gpio_config(&low);
    for (gpio_num_t p : {pin::kEpdCs, pin::kEpdClk, pin::kEpdMosi, pin::kEpdMiso, pin::kEpdDc, pin::kEpdReset}) {
      gpio_set_level(p, 0);
    }
    gpio_set_level(pin::kEpdPower, 0);
  }
  s_powered = on;
  return ESP_OK;
}

// Powers the panel for one refresh and switches it off again.
template <typename F>
esp_err_t powered(F refresh) {
  ESP_RETURN_ON_ERROR(power(true), kTag, "power");
  const esp_err_t err = refresh();
  power(false);
  return err;
}

}  // namespace

esp_err_t init() {
  s_powered = true;  // so power(false) sets every line low, whatever state the boot left it in
  ESP_RETURN_ON_ERROR(power(false), kTag, "power");
  gpio_config_t in = {};
  in.pin_bit_mask = 1ULL << pin::kEpdBusy;
  in.mode = GPIO_MODE_INPUT;
  ESP_RETURN_ON_ERROR(gpio_config(&in), kTag, "busy");
  s_dma = static_cast<uint8_t *>(heap_caps_malloc(kChunk, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
  if (s_dma == nullptr) return ESP_ERR_NO_MEM;
  if (s_controller == Controller::Unknown) return powered(detect);
  return ESP_OK;
}

Controller controller() { return s_controller; }

const char *controller_name() {
  switch (s_controller) {
    case Controller::Ssd1677: return "SSD1677";
    case Controller::Ssd2677: return "SSD2677";
    case Controller::Unknown: break;
  }
  return "unknown";
}

void set_temperature(float celsius) { s_temperature = int(celsius + (celsius < 0 ? -0.5f : 0.5f)); }

esp_err_t show_gray4(const uint8_t *frame) {
  const int64_t start = esp_timer_get_time();
  const esp_err_t err =
      powered([&] { return s_controller == Controller::Ssd2677 ? ssd2677_gray4(frame) : ssd1677_gray4(frame); });
  ESP_LOGI(kTag, "Grey refresh: %s, %lld ms", esp_err_to_name(err), (esp_timer_get_time() - start) / 1000);
  return err;
}

esp_err_t show_mono(const uint8_t *mono, const uint8_t *previous) {
  const int64_t start = esp_timer_get_time();
  const esp_err_t err = powered(
      [&] { return s_controller == Controller::Ssd2677 ? ssd2677_mono(mono, previous) : ssd1677_mono(mono, previous); });
  ESP_LOGI(kTag, "%s refresh: %s, %lld ms", previous ? "Partial" : "Black-and-white", esp_err_to_name(err),
           (esp_timer_get_time() - start) / 1000);
  return err;
}

}  // namespace display
