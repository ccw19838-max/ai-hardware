#include <assert.h>
#include <stdio.h>
#include "paint.h"
#ifdef NDEBUG
#error Tests require active assertions
#endif

static Input latest;
static Pixel screen[W * W];

void step(Input e) {
    latest = e;
}

void draw(uint32_t now) {
    (void)now;
    fill(0);
    box(180, 180, 64, 48, 12, 0xff0000);
    dot(44, 45, 14, 0x00ff00);
    ring(120, 110, 12, 2, 0x0000ff);
}

int main(void) {
    frame(screen, 0, 0, 0, 0);
    assert(screen[180 * W + 180] == 0xf800 && screen[156 * W + 148] == 0);
    assert(screen[45 * W + 44] == 0x07e0 && screen[110 * W + 132] == 0x001f);
    frame(screen, 10, 1, 90, 100);
    assert(latest.pressed && latest.down && !tap(latest));
    frame(screen, 50, 1, 95, 101);
    assert(!latest.pressed && latest.held == 40 && latest.sx == 90);
    frame(screen, 80, 0, 95, 101);
    assert(tap(latest) && latest.released);
    frame(screen, 90, 0, 95, 101);
    assert(!tap(latest));
    frame(screen, 100, 1, 10, 10);
    frame(screen, 135, 1, 81, 10);
    frame(screen, 140, 0, 10, 10);
    assert(!tap(latest));
    frame(screen, 150, 1, 32, 33);
    frame(screen, 300, -1, 32, 33);
    assert(latest.cancel && !latest.released);
    frame(screen, 310, 1, 32, 33);
    frame(screen, 320, 0, 32, 33);
    assert(!tap(latest));
    frame(screen, UINT32_MAX - 19, 1, 32, 33);
    frame(screen, 10, 0, 32, 33);
    assert(tap(latest) && latest.held == 30);
    puts("OK: RGB565 geometry, press, tap, swipe, contact loss, time wrap");
    return 0;
}
