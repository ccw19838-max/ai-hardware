#include "board.h"
#include "paint.h"
#include "audio.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_psram.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "miao_app";
_Static_assert(LCD_BACKLIGHT == 43 && LCD_RESET == 3, "Miao V1.3 pin mismatch");
_Static_assert(W == LCD_WIDTH, "UI and display dimensions must match");

static uint32_t millis(void) {
    return (uint32_t)(esp_timer_get_time() / 1000);
}

// A driver error should leave a useful log instead of rebooting in a loop.
static void report_failure(const char *stage, esp_err_t error) {
    for (;;) {
        ESP_LOGE(TAG, "%s stopped: %s", stage, esp_err_to_name(error));
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}

void app_main(void) {
    ESP_LOGI(TAG, "Miao V1.3 N16R8, BL=43, reset=%d, PSRAM=%u KiB", (int)esp_reset_reason(),
             (unsigned)(esp_psram_get_size() / 1024));
    Pixel *screen = heap_caps_malloc(W * W * sizeof(*screen), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!screen) {
        report_failure("framebuffer", ESP_ERR_NO_MEM);
    }
    esp_err_t err = display_init();
    if (err != ESP_OK) {
        report_failure("panel", err);
    }

    ESP_LOGI(TAG, "F: sending first frame");
    frame(screen, millis(), 0, 0, 0);
    err = display_frame(screen);
    if (err != ESP_OK) {
        report_failure("first frame", err);
    }
    ESP_LOGI(TAG, "G: first frame transferred, ramping backlight");
    err = backlight_fade_in();
    if (err != ESP_OK) {
        report_failure("backlight", err);
    }
    ESP_LOGI(TAG, "H: backlight at 75%%, starting CST816S");
    i2c_master_bus_handle_t bus;
    err = touch_init(&bus);
    if (err != ESP_OK) {
        report_failure("touch init", err);
    }
    err = audio_init(bus);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "audio disabled, continuing silently: %s", esp_err_to_name(err));
    }

    bool down = false;
    int x = 0, y = 0;
    uint32_t last_read = millis(), last_frame = last_read, last_log = last_read;
    unsigned frames = 1, reads = 0, errors = 0, taps = 0;
    bool lost = false;
    for (;;) {
        bool was_down = down;
        err = touch_read(&down, &x, &y);
        uint32_t now = millis();
        bool cancel = false;
        if (err == ESP_OK) {
            if (++reads == 1 || lost) {
                ESP_LOGI(TAG, "touch data available");
            }
            lost = false;
            last_read = now;
            if (!was_down && down) {
                ++taps;
            }
        } else {
            ++errors;
            if (!lost && now - last_read >= 130) {
                // A lost sample must never be treated as a swipe or a tap.
                cancel = true;
                down = false;
                lost = true;
                ESP_LOGW(TAG, "touch lost: %s", esp_err_to_name(err));
            }
        }
        if (cancel || was_down != down || now - last_frame >= 42) {
            frame(screen, now, cancel ? -1 : (int)down, x, y);
            err = display_frame(screen);
            if (err != ESP_OK) {
                report_failure("frame transfer", err);
            }
            ++frames;
            last_frame = now;
        }
        if (now - last_log >= 5000) {
            ESP_LOGI(TAG, "frames=%u touch_ok=%u touch_err=%u presses=%u", frames, reads, errors,
                     taps);
            last_log = now;
        }
        vTaskDelay(pdMS_TO_TICKS(lost ? 60 : 7));
    }
}
