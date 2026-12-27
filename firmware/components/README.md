# Components

| Component | Origin |
|---|---|
| `logic/` | Ours: the pure C++ behind the apps (weather, outfit, schedule, drawing, service JSON). `make test` runs its unit tests on the Mac. |
| `gt911/`, `pcf8563/` | Seeed's [OSHW-reTerminal-Sticky](https://github.com/Seeed-Projects/OSHW-reTerminal-Sticky) `examples/esp-idf/components/` at commit `7b47ebec7148d90cd5e2374e9a30e41ecc1e879d`, MIT ([LICENSE-seeed](LICENSE-seeed)). One local patch: `gt911.cpp` logs its diagnostics with `ESP_LOGD` instead of Seeed's optional `debug_logging` component. |

The e-paper driver in `main/display.cpp` is ours but follows the command sequences of Seeed's `seeed_epaper` component (SSD1677, SSD2677; same commit and licence), restructured so that every refresh is self-contained: the caller passes the previous frame, so a partial refresh also works after deep sleep. The pin map, power latch and touch coordinate mapping come from Seeed's `dashboard` example.
