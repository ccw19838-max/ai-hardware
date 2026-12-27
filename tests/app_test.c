// Extend these assertions with the behavior requested for this application.
#include <assert.h>
#include <stdio.h>
#include "paint.h"
#include "audio.h"

static Pixel screen[W * W];
static unsigned play_count;

void audio_play(const int16_t *samples, size_t count) {
    if (count) {
        assert(samples != NULL);
        ++play_count;
    }
}

int main(void) {
    frame(screen, 0, 0, 0, 0);
    frame(screen, 1000, 1, 180, 180);
    frame(screen, 1080, 0, 180, 180);
    frame(screen, 2500, 0, 180, 180);
    printf("App smoke test: 4 frames, %u audio requests (no device)\n", play_count);
    return 0;
}
