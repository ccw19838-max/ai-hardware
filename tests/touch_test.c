#include <assert.h>
#include "../main/touch_sample.h"

int main(void) {
    bool down = false;
    int x = -1, y = -1;
    const uint8_t start[] = {1, 0, 0, 0, 0};
    const uint8_t move[] = {1, 0x81, 0x67, 0x11, 0x2c};
    const uint8_t bad_x[] = {1, 1, 0x68, 0, 0};
    const uint8_t bad_y[] = {1, 0, 0, 1, 0x68};
    const uint8_t multi[] = {2, 0, 90, 0, 65};
    const uint8_t release[] = {0, 0xff, 0xff, 0xff, 0xff};

    assert(decode_touch(start, 360, &down, &x, &y));
    assert(down && x == 0 && y == 0);
    assert(decode_touch(move, 360, &down, &x, &y));
    assert(down && x == 359 && y == 300);
    assert(!decode_touch(bad_x, 360, &down, &x, &y));
    assert(!decode_touch(bad_y, 360, &down, &x, &y));
    assert(!decode_touch(multi, 360, &down, &x, &y));
    assert(down && x == 359 && y == 300);
    assert(decode_touch(release, 360, &down, &x, &y));
    assert(!down && x == 359 && y == 300);
    return 0;
}
