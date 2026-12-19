set(srcdirs core libs/Preferences libs/WiFi libs/Wire libs/SPI device app nimble sensor button)
set(files "")
foreach(dir IN LISTS srcdirs)
    file(GLOB_RECURSE sources "${CMAKE_CURRENT_SOURCE_DIR}/${dir}/*.c" "${CMAKE_CURRENT_SOURCE_DIR}/${dir}/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/${dir}/*.S")
    list(APPEND files ${sources})
endforeach()
idf_component_register(SRCS ${files}
    INCLUDE_DIRS variant ${srcdirs} rapidjson json
    REQUIRES esp_pm esp_timer esp_adc_cal driver spi_flash bt nvs_flash app_update spiffs mbedtls esp_wifi esp_netif esp_eth bootloader_support esp_ipc wpa_supplicant mdns esp_lcd wifi_provisioning)
target_compile_definitions(${COMPONENT_LIB} PUBLIC
    ARDUINO=10812 ARDUINO_ARCH_ESP32 ARDUINO_ESP32S3_DEV ESP32 ARDUINO_BOARD="T5-ePaper-S3" ARDUINO_VARIANT="esp32s3"
    ARDUINO_USB_CDC_ON_BOOT=1 ARDUINO_USB_MODE=1 BOARD_HAS_PSRAM F_CPU=240000000L CORE_DEBUG_LEVEL=0
    LILYGO_T5_EPD47_S3 NIVEA_AUTO_PM=1)
# Keep PlatformIO's existing bounded formatting and RapidJSON diagnostics as warnings.
set_source_files_properties("app/pages.cpp" "app/sync_view.cpp" "app/bridge_client.cpp" "app/receiver.cpp"
    PROPERTIES COMPILE_OPTIONS "-Wno-error=format-truncation;-Wno-error=class-memaccess")
target_link_libraries(${COMPONENT_LIB} INTERFACE "-u _Z5setupv -u _Z4loopv")
# PlatformIO tolerates the legacy implicit declaration of round() in epd_driver.c.
set_source_files_properties("device/epd_driver.c" PROPERTIES COMPILE_OPTIONS "-include;math.h")
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_light_sleep_start")
