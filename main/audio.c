#include "audio.h"
#include <string.h>
#include "board.h"
#include "driver/i2s_std.h"
#include "esp_check.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "miao_audio";
enum { SAMPLE_RATE = 16000, VOLUME = 58, BLOCK_SAMPLES = 160 };
typedef struct {
    const int16_t *samples;
    size_t count;
} Clip;

static QueueHandle_t requests;
static esp_codec_dev_handle_t speaker;
static Clip startup;
static bool initialized;

static esp_err_t speaker_init(i2c_master_bus_handle_t bus) {
    ESP_RETURN_ON_ERROR(i2c_master_probe(bus, ES8311_CODEC_DEFAULT_ADDR >> 1, 50), TAG,
                        "ES8311 unavailable");
    i2s_chan_handle_t tx = NULL;
    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan.dma_desc_num = 4;
    chan.dma_frame_num = BLOCK_SAMPLES;
    chan.auto_clear_after_cb = true;
    ESP_RETURN_ON_ERROR(i2s_new_channel(&chan, &tx, NULL), TAG, "I2S TX");
    const i2s_std_config_t std = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE),
        .slot_cfg =
            I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg =
            {
                .mclk = AUDIO_MCLK,
                .bclk = AUDIO_BCLK,
                .ws = AUDIO_WS,
                .dout = AUDIO_DOUT,
                .din = I2S_GPIO_UNUSED,
            },
    };
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(tx, &std), TAG, "I2S format");
    ESP_RETURN_ON_ERROR(i2s_channel_enable(tx), TAG, "I2S enable");
    audio_codec_i2s_cfg_t data = {.port = I2S_NUM_0, .tx_handle = tx};
    audio_codec_i2c_cfg_t ctrl = {
        .port = I2C_NUM_0,
        .addr = ES8311_CODEC_DEFAULT_ADDR,
        .bus_handle = bus,
    };
    es8311_codec_cfg_t dac = {
        .ctrl_if = audio_codec_new_i2c_ctrl(&ctrl),
        .gpio_if = audio_codec_new_gpio(),
        .codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC,
        .pa_pin = AUDIO_PA,
        .use_mclk = true,
        .hw_gain = {.pa_voltage = 5.0f, .codec_dac_voltage = 3.3f},
    };
    ESP_RETURN_ON_FALSE(dac.ctrl_if && dac.gpio_if, ESP_FAIL, TAG, "codec control");
    esp_codec_dev_cfg_t device = {
        .dev_type = ESP_CODEC_DEV_TYPE_OUT,
        .codec_if = es8311_codec_new(&dac),
        .data_if = audio_codec_new_i2s_data(&data),
    };
    ESP_RETURN_ON_FALSE(device.codec_if && device.data_if, ESP_FAIL, TAG, "DAC init");
    speaker = esp_codec_dev_new(&device);
    ESP_RETURN_ON_FALSE(speaker, ESP_ERR_NO_MEM, TAG, "speaker");
    esp_codec_dev_sample_info_t format = {
        .bits_per_sample = 16,
        .channel = 1,
        .sample_rate = SAMPLE_RATE,
    };
    ESP_RETURN_ON_ERROR(esp_codec_dev_open(speaker, &format), TAG, "open speaker");
    ESP_RETURN_ON_ERROR(esp_codec_dev_set_out_vol(speaker, VOLUME), TAG, "volume");
    return ESP_OK;
}

static void play_task(void *arg) {
    Clip clip;
    int16_t block[BLOCK_SAMPLES];
    while (xQueueReceive(requests, &clip, portMAX_DELAY)) {
        while (clip.count && uxQueueMessagesWaiting(requests) == 0) {
            size_t count = clip.count > BLOCK_SAMPLES ? BLOCK_SAMPLES : clip.count;
            memcpy(block, clip.samples, count * sizeof(*block));
            if (esp_codec_dev_write(speaker, block, count * sizeof(*block)) != ESP_CODEC_DEV_OK) {
                ESP_LOGW(TAG, "Playback interrupted");
                break;
            }
            clip.count -= count;
            clip.samples += count;
        }
    }
    vTaskDelete(NULL);
}

void audio_play(const int16_t *samples, size_t count) {
    Clip next = {samples, samples ? count : 0};
    if (requests) {
        xQueueOverwrite(requests, &next);
    } else if (!initialized) {
        startup = next;  // The first frame precedes I2C initialization.
    }
}

esp_err_t audio_init(i2c_master_bus_handle_t bus) {
    initialized = true;
    ESP_RETURN_ON_ERROR(speaker_init(bus), TAG, "speaker init");
    requests = xQueueCreate(1, sizeof(Clip));
    if (!requests || xTaskCreate(play_task, "miao_tx", 4096, NULL, 3, NULL) != pdPASS) {
        if (requests) vQueueDelete(requests);
        requests = NULL;
        esp_codec_dev_close(speaker);
        return ESP_ERR_NO_MEM;
    }
    if (startup.count) xQueueOverwrite(requests, &startup);
    return ESP_OK;
}
