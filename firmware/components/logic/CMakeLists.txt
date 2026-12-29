# Pure C++ with no ESP-IDF dependencies except cJSON, so `make test` builds the same sources on the host.
idf_component_register(
    SRCS "weather.cpp" "schedule.cpp" "gfx.cpp" "drawings.cpp" "agenda.cpp" "tilt.cpp"
    INCLUDE_DIRS "."
    PRIV_REQUIRES json
)
