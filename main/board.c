#include "board.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_st77916.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "disp_init_data.h"
#include "touch_sample.h"

static const char *TAG = "miao_board";
static esp_lcd_panel_handle_t lcd;
static i2c_master_dev_handle_t touch;
static SemaphoreHandle_t sent;
static DMA_ATTR uint16_t stripe[LCD_WIDTH * STRIPE_ROWS];

_Static_assert(LCD_WIDTH % STRIPE_ROWS == 0, "The last stripe must be complete");

static bool transfer_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *event,
                          void *context) {
    BaseType_t wake = pdFALSE;
    xSemaphoreGiveFromISR(sent, &wake);
    return wake == pdTRUE;
}

static esp_err_t drive_low(gpio_num_t pin) {
    // Set the latch before changing direction to avoid a high pulse.
    const gpio_config_t config = {
        .pin_bit_mask = 1ULL << pin,
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_set_level(pin, 0), TAG, "preload GPIO%d", pin);
    return gpio_config(&config);
}

esp_err_t display_init(void) {
    // Allow a USB monitor to reconnect before the first output transition.
    vTaskDelay(pdMS_TO_TICKS(700));
    ESP_LOGI(TAG, "A: backlight off GPIO%d", LCD_BACKLIGHT);
    vTaskDelay(pdMS_TO_TICKS(60));
    ESP_RETURN_ON_ERROR(drive_low(LCD_BACKLIGHT), TAG, "backlight");
    ESP_LOGI(TAG, "B: hold LCD reset GPIO%d low", LCD_RESET);
    vTaskDelay(pdMS_TO_TICKS(60));
    ESP_RETURN_ON_ERROR(drive_low(LCD_RESET), TAG, "LCD reset");
    ESP_LOGI(TAG, "C: enable peripheral power GPIO%d low", POWER_CTRL);
    vTaskDelay(pdMS_TO_TICKS(60));
    ESP_RETURN_ON_ERROR(drive_low(POWER_CTRL), TAG, "peripheral power");
    vTaskDelay(pdMS_TO_TICKS(250));

    ESP_LOGI(TAG, "D: start ST77916 QSPI");
    sent = xSemaphoreCreateBinary();
    ESP_RETURN_ON_FALSE(sent, ESP_ERR_NO_MEM, TAG, "display semaphore");
    const spi_bus_config_t bus =
        ST77916_PANEL_BUS_QSPI_CONFIG(LCD_CLOCK, LCD_D0, LCD_D1, LCD_D2, LCD_D3, sizeof(stripe));
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "SPI2");
    esp_lcd_panel_io_spi_config_t spi = ST77916_PANEL_IO_QSPI_CONFIG(LCD_CS, transfer_done, NULL);
    spi.trans_queue_depth = 2;
    esp_lcd_panel_io_handle_t io;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &spi, &io), TAG,
                        "panel IO");
    static const st77916_vendor_config_t vendor = {
        .init_cmds = disp_init_data,
        .init_cmds_size = sizeof(disp_init_data) / sizeof(disp_init_data[0]),
        .flags.use_qspi_interface = 1,
    };
    const esp_lcd_panel_dev_config_t panel = {
        .reset_gpio_num = LCD_RESET,
        .flags.reset_active_high = LCD_RESET_ACTIVE_HIGH,
        .bits_per_pixel = 16,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .vendor_config = (void *)&vendor,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_st77916(io, &panel, &lcd), TAG, "ST77916");
    ESP_LOGI(TAG, "E: release active-low LCD reset and initialize panel");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(lcd), TAG, "panel reset");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(lcd), TAG, "panel init");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(lcd, true), TAG, "display on");
    return ESP_OK;
}

esp_err_t display_frame(const uint16_t *pixels) {
    for (int top = 0; top < LCD_WIDTH; top += STRIPE_ROWS) {
        for (int i = 0; i < LCD_WIDTH * STRIPE_ROWS; ++i) {
            stripe[i] = __builtin_bswap16(pixels[top * LCD_WIDTH + i]);
        }
        ESP_RETURN_ON_ERROR(
            esp_lcd_panel_draw_bitmap(lcd, 0, top, LCD_WIDTH, top + STRIPE_ROWS, stripe), TAG,
            "draw row %d", top);
        // The single DMA buffer cannot be reused until the ISR signals completion.
        ESP_RETURN_ON_FALSE(xSemaphoreTake(sent, pdMS_TO_TICKS(500)) == pdTRUE, ESP_ERR_TIMEOUT, TAG,
                            "DMA timeout at row %d", top);
    }
    return ESP_OK;
}

esp_err_t backlight_fade_in(void) {
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = 25000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    const ledc_channel_config_t channel = {
        .gpio_num = LCD_BACKLIGHT,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "PWM timer");
    ESP_RETURN_ON_ERROR(ledc_channel_config(&channel), TAG, "PWM channel");
    // Ramp to 75% after the first frame.
    for (int percent = 1; percent <= 75; ++percent) {
        int duty = 1023 * percent / 100;
        ESP_RETURN_ON_ERROR(ledc_set_duty(channel.speed_mode, channel.channel, duty), TAG, "duty");
        ESP_RETURN_ON_ERROR(ledc_update_duty(channel.speed_mode, channel.channel), TAG, "PWM");
        vTaskDelay(pdMS_TO_TICKS(3));
    }
    return ESP_OK;
}

esp_err_t touch_init(i2c_master_bus_handle_t *bus) {
    const i2c_master_bus_config_t config = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = TOUCH_SDA,
        .scl_io_num = TOUCH_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    const i2c_device_config_t device = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = 0x15,
        .scl_speed_hz = 400000,
    };
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&config, bus), TAG, "touch bus");
    return i2c_master_bus_add_device(*bus, &device, &touch);
}

esp_err_t touch_read(bool *down, int *x, int *y) {
    // Use a finite timeout on the I2C transfer. Do not wait for a touch IRQ.
    const uint8_t reg = 0x02;
    uint8_t data[5];
    esp_err_t err = i2c_master_transmit_receive(touch, &reg, 1, data, sizeof(data), 25);
    if (err != ESP_OK) {
        return err;
    }
    return decode_touch(data, LCD_WIDTH, down, x, y) ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}
