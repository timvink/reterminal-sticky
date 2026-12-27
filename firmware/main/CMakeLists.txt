# Generated before the build by the Makefile (firmware/gen/): assets, secrets and build settings.
set(gen "${CMAKE_BINARY_DIR}/gen")
foreach(f assets.bin assets.cpp secrets.h config.h)
    if(NOT EXISTS "${gen}/${f}")
        message(FATAL_ERROR "${gen}/${f} is missing: build with 'make build' from the repo root")
    endif()
endforeach()

idf_component_register(
    SRCS "main.cpp" "board.cpp" "display.cpp" "sensors.cpp" "touch.cpp" "mic.cpp" "net.cpp" "store.cpp" "ui.cpp"
         "assets_lookup.cpp" "${gen}/assets.cpp"
    INCLUDE_DIRS "." "${gen}"
    REQUIRES esp_driver_gpio esp_driver_i2c esp_driver_spi esp_driver_i2s esp_pm esp_timer nvs_flash
             esp_wifi esp_netif esp_http_client esp-tls mbedtls esp_partition gt911 pcf8563 logic
)
target_add_binary_data(${COMPONENT_TARGET} "${gen}/assets.bin" BINARY)
if(STICKY_ON_BATTERY)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE STICKY_ON_BATTERY=1)
endif()
