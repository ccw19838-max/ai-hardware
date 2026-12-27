#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

enum {
    LCD_WIDTH = 360,
    STRIPE_ROWS = 20,
    LCD_RESET = 3,
    LCD_RESET_ACTIVE_HIGH = 0,
    LCD_BACKLIGHT = 43,  // U8 pin 37 (TXD0) -> LCD_BLK -> Q2.
    LCD_TE = 8,
    POWER_CTRL = 9,
    LCD_CLOCK = 18,
    LCD_CS = 14,
    LCD_D0 = 46,
    LCD_D1 = 13,
    LCD_D2 = 11,
    LCD_D3 = 12,
    TOUCH_SDA = 2,
    TOUCH_SCL = 1,
    AUDIO_MCLK = 42,
    AUDIO_BCLK = 40,
    AUDIO_WS = 39,
    AUDIO_DOUT = 41,
    AUDIO_PA = 4,
};

esp_err_t display_init(void);
esp_err_t display_frame(const uint16_t *pixels);
esp_err_t backlight_fade_in(void);
esp_err_t touch_init(i2c_master_bus_handle_t *bus);
esp_err_t touch_read(bool *down, int *x, int *y);
