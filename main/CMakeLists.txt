idf_component_register(
    SRCS "app.c" "paint.c" "board.c" "main.c" "audio.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES esp_driver_gpio esp_driver_i2c esp_driver_ledc esp_driver_spi
                  esp_lcd esp_timer esp_psram esp_driver_i2s esp_codec_dev
)
if(NOT CONFIG_IDF_TARGET_ESP32S3 OR NOT CONFIG_ESPTOOLPY_FLASHSIZE_16MB
   OR NOT CONFIG_ESPTOOLPY_FLASHMODE_DIO OR NOT CONFIG_ESPTOOLPY_FLASHFREQ_80M
   OR CONFIG_ESPTOOLPY_OCT_FLASH OR NOT CONFIG_SPIRAM_MODE_OCT
   OR NOT CONFIG_PARTITION_TABLE_SINGLE_APP_LARGE OR NOT CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG)
    message(FATAL_ERROR "Miao V1.3 requires S3 N16R8, DIO 80 MHz, octal PSRAM, single app and USB console.")
endif()
target_compile_options(${COMPONENT_LIB} PRIVATE -Werror=implicit-function-declaration)
