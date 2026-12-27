// Wi-Fi (the networks in secrets.h), time from SNTP, and HTTP(S) requests.
#pragma once

#include <cstddef>
#include <cstdint>

namespace net {

// Joins the first known network in range: the last one that worked first, by its saved channel and BSSID.
bool connect();
// Switches the radio off.
void disconnect();

// Sets the system time and the PCF8563 from SNTP. Needs a connection.
bool sync_time();

struct Response {
  int status = 0;           // HTTP status, 0 if the request failed
  uint8_t *body = nullptr;  // in PSRAM, NUL-terminated; release()
  size_t len = 0;
};
void release(Response &r);

// One request. token: sent as a Bearer token if not null. The body is cut at max_len bytes.
Response request(const char *method, const char *url, const char *token, const char *content_type,
                 const uint8_t *body, size_t body_len, size_t max_len);

}  // namespace net
