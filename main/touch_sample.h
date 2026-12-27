#pragma once

#include <stdbool.h>
#include <stdint.h>

// CST816S, registers 0x02 through 0x06. Keep the last position on release.
static inline bool decode_touch(const uint8_t data[5], int extent, bool *down, int *x, int *y) {
    if (data[0] == 0) {
        *down = false;
        return true;
    }
    int px = ((data[1] & 0x0f) << 8) | data[2];
    int py = ((data[3] & 0x0f) << 8) | data[4];
    if (data[0] != 1 || px >= extent || py >= extent) {
        return false;
    }
    *x = px;
    *y = py;
    *down = true;
    return true;
}
