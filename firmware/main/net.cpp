#include "net.h"

#include <cstring>
#include <ctime>
#include <sys/time.h>

#include "esp_attr.h"
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "secrets.h"
#include "sensors.h"

namespace net {
namespace {

constexpr char kTag[] = "net";
constexpr EventBits_t kGotIp = 1, kFailed = 2;
EventGroupHandle_t s_events = nullptr;
bool s_started = false;
constexpr int kNetworkCount = int(sizeof secrets::kNetworks / sizeof secrets::kNetworks[0]);

// The network that worked last time, for a connect without scanning.
// Every member initialised, so the compiler places it in RTC memory as is, with no constructor resetting it on wake.
struct Last {
  int8_t index = -1;
  uint8_t channel = 0;
  uint8_t bssid[6] = {};
};
RTC_DATA_ATTR Last s_last;

void on_event(void *, esp_event_base_t base, int32_t id, void *data) {
  if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    ESP_LOGI(kTag, "Disconnected: reason %d", static_cast<wifi_event_sta_disconnected_t *>(data)->reason);
    xEventGroupSetBits(s_events, kFailed);
  } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    xEventGroupSetBits(s_events, kGotIp);
  }
}

void init_once() {
  static bool done = false;
  if (done) return;
  done = true;
  s_events = xEventGroupCreate();
  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());
  esp_netif_create_default_wifi_sta();
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  ESP_ERROR_CHECK(esp_wifi_init(&cfg));
  ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
  ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, nullptr));
  ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, nullptr));
  ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
}

bool attempt(int index, const Last *hint, int timeout_ms) {
  const secrets::Network &n = secrets::kNetworks[index];
  wifi_config_t c = {};
  strlcpy(reinterpret_cast<char *>(c.sta.ssid), n.ssid, sizeof c.sta.ssid);
  strlcpy(reinterpret_cast<char *>(c.sta.password), n.password, sizeof c.sta.password);
  c.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
  if (hint != nullptr) {
    c.sta.channel = hint->channel;
    c.sta.bssid_set = true;
    memcpy(c.sta.bssid, hint->bssid, 6);
  }
  esp_wifi_set_config(WIFI_IF_STA, &c);
  if (!s_started) {
    ESP_ERROR_CHECK(esp_wifi_start());
    s_started = true;
  }
  // The mesh access points now and then fail an authentication (seen once: auth -> init after 1 s): try again.
  const int64_t end = esp_timer_get_time() + int64_t(timeout_ms) * 1000;
  for (int tries = 0; tries < 3; ++tries) {
    const int64_t left_ms = (end - esp_timer_get_time()) / 1000;
    if (left_ms <= 0) break;
    xEventGroupClearBits(s_events, kGotIp | kFailed);
    esp_wifi_connect();
    const EventBits_t bits = xEventGroupWaitBits(s_events, kGotIp | kFailed, pdTRUE, pdFALSE, pdMS_TO_TICKS(left_ms));
    if (bits & kGotIp) {
      wifi_ap_record_t ap;
      if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        s_last.index = int8_t(index);
        s_last.channel = ap.primary;
        memcpy(s_last.bssid, ap.bssid, 6);
      }
      return true;
    }
    if (!(bits & kFailed)) break;  // timed out
  }
  esp_wifi_disconnect();
  return false;
}

// The known network with the strongest signal, from a scan (about 2 s), or -1.
int scan() {
  if (!s_started) {
    ESP_ERROR_CHECK(esp_wifi_start());
    s_started = true;
  }
  if (esp_wifi_scan_start(nullptr, true) != ESP_OK) return -1;
  uint16_t n = 16;
  wifi_ap_record_t aps[16];
  if (esp_wifi_scan_get_ap_records(&n, aps) != ESP_OK) return -1;
  for (uint16_t i = 0; i < n; ++i)  // sorted by signal strength
    for (int k = 0; k < kNetworkCount; ++k)
      if (strcmp(reinterpret_cast<const char *>(aps[i].ssid), secrets::kNetworks[k].ssid) == 0) return k;
  return -1;
}

}  // namespace

bool connect() {
  init_once();
  const int64_t start = esp_timer_get_time();
  // The last network by its channel and access point first: no scan, about a second.
  bool ok = s_last.index >= 0 && s_last.index < kNetworkCount && attempt(s_last.index, &s_last, 5000);
  if (!ok) {
    const int k = scan();
    ok = k >= 0 && attempt(k, nullptr, 10000);
  }
  if (ok) {
    esp_netif_ip_info_t ip = {};
    esp_netif_get_ip_info(esp_netif_get_handle_from_ifkey("WIFI_STA_DEF"), &ip);
    ESP_LOGI(kTag, "Joined %s in %lld ms, IP " IPSTR, secrets::kNetworks[s_last.index].ssid,
             (esp_timer_get_time() - start) / 1000, IP2STR(&ip.ip));
  } else {
    s_last.index = -1;
    ESP_LOGW(kTag, "No known network (%lld ms)", (esp_timer_get_time() - start) / 1000);
    disconnect();
  }
  return ok;
}

void disconnect() {
  if (!s_started) return;
  esp_wifi_disconnect();
  esp_wifi_stop();
  s_started = false;
}

bool sync_time() {
  esp_sntp_config_t c = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
  esp_netif_sntp_init(&c);
  const bool ok = esp_netif_sntp_sync_wait(pdMS_TO_TICKS(8000)) == ESP_OK;
  esp_netif_sntp_deinit();
  if (ok) {
    timeval tv;
    gettimeofday(&tv, nullptr);
    sensors::rtc_write(tv.tv_sec);
    ESP_LOGI(kTag, "Time set from SNTP: %lld", (long long)tv.tv_sec);
  } else {
    ESP_LOGW(kTag, "SNTP failed");
  }
  return ok;
}

void release(Response &r) {
  heap_caps_free(r.body);
  r.body = nullptr;
  r.len = 0;
}

Response request(const char *method, const char *url, const char *token, const char *content_type,
                 const uint8_t *body, size_t body_len, size_t max_len) {
  Response r;
  esp_http_client_config_t c = {};
  c.url = url;
  c.timeout_ms = 15000;
  c.crt_bundle_attach = esp_crt_bundle_attach;
  c.buffer_size = 2048;
  c.method = strcmp(method, "POST") == 0 ? HTTP_METHOD_POST : HTTP_METHOD_GET;
  esp_http_client_handle_t h = esp_http_client_init(&c);
  if (h == nullptr) return r;
  if (token != nullptr) {
    char auth[128];
    snprintf(auth, sizeof auth, "Bearer %s", token);
    esp_http_client_set_header(h, "Authorization", auth);
  }
  if (content_type != nullptr) esp_http_client_set_header(h, "Content-Type", content_type);
  const int64_t start = esp_timer_get_time();
  if (esp_http_client_open(h, int(body_len)) == ESP_OK) {
    bool sent = true;
    for (size_t off = 0; off < body_len && sent;) {
      const int n = esp_http_client_write(h, reinterpret_cast<const char *>(body) + off, int(body_len - off));
      sent = n > 0;
      off += n > 0 ? size_t(n) : 0;
    }
    if (sent && esp_http_client_fetch_headers(h) >= 0) {
      r.status = esp_http_client_get_status_code(h);
      r.body = static_cast<uint8_t *>(heap_caps_malloc(max_len + 1, MALLOC_CAP_SPIRAM));
      int n;
      while (r.body != nullptr && r.len < max_len &&
             (n = esp_http_client_read(h, reinterpret_cast<char *>(r.body) + r.len, int(max_len - r.len))) > 0)
        r.len += size_t(n);
      if (r.body != nullptr) r.body[r.len] = 0;
    }
  }
  esp_http_client_cleanup(h);
  ESP_LOGI(kTag, "%s %s: %d, %u bytes, %lld ms", method, url, r.status, unsigned(r.len),
           (esp_timer_get_time() - start) / 1000);
  return r;
}

}  // namespace net
