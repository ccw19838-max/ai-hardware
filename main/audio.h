#pragma once
#include <stdint.h>
#include <stddef.h>

// 16 kHz mono PCM. Keep the buffer alive until playback finishes.
// A new clip replaces the old one. Use audio_play(NULL, 0) to stop.
void audio_play(const int16_t *samples, size_t count);

#ifdef ESP_PLATFORM
#include "driver/i2c_master.h"
esp_err_t audio_init(i2c_master_bus_handle_t bus);
#endif
