// Host stand-in for ESP-IDF's logging, for the screen preview.
#pragma once
#include <cstdio>
#define ESP_LOGW(tag, fmt, ...) std::fprintf(stderr, "W %s: " fmt "\n", tag, ##__VA_ARGS__)
