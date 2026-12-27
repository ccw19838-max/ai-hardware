#include "paint.h"

static Pixel *pixels;
static Input touch;
static uint32_t began;

void frame(Pixel *screen, uint32_t now, int down, int x, int y) {
    // A broken contact cannot turn into a tap when I2C recovers.
    static bool wait_for_up;
    if (down < 0) wait_for_up = true;
    if (wait_for_up && down > 0)
        down = 0;
    else if (down == 0)
        wait_for_up = false;
    pixels = screen;
    touch.now = now;
    touch.cancel = down < 0;
    touch.pressed = down > 0 && !touch.down;
    touch.released = down == 0 && touch.down;
    touch.down = down > 0;
    if (touch.pressed) {
        began = now;
        touch.sx = x;
        touch.sy = y;
        touch.distance2 = 0;
    }
    if (touch.down || touch.released) {
        touch.x = x;
        touch.y = y;
        touch.distance2 = max2(touch.distance2, sq(x - touch.sx) + sq(y - touch.sy));
    }
    touch.held = now - began;
    step(touch);
    draw(now);
}

static inline Pixel rgb(Color c) {
    return ((c >> 8) & 0xf800) | ((c >> 5) & 0x7e0) | ((c >> 3) & 31);
}
static inline Color unpack(Pixel p) {
    return ((p & 0xf800) << 8) | ((p & 0x7e0) << 5) | ((p & 31) << 3);
}
Color mix(Color a, Color b, int amount) {
    unsigned n = clamp(amount, 0, 256), m = 256 - n;
    return ((((a & 0xff00ff) * m + (b & 0xff00ff) * n) >> 8) & 0xff00ff) |
           ((((a & 0xff00) * m + (b & 0xff00) * n) >> 8) & 0xff00);
}
static inline void tint(int x, int y, Color c, int alpha) {
    if ((unsigned)x >= W || (unsigned)y >= W || alpha <= 0) return;
    Pixel *p = &pixels[y * W + x];
    *p = rgb(alpha >= 255 ? c : mix(unpack(*p), c, alpha));
}
static inline void span(int y, int left, int right, Pixel c) {
    if ((unsigned)y >= W) return;
    left = max2(left, 0);
    right = min2(right, W - 1);
    for (int x = left; x <= right; x++) pixels[y * W + x] = c;
}
void fill(Color c) {
    Pixel p = rgb(c);
    for (int i = 0; i < W * W; ++i) pixels[i] = p;
}
void gradient(Color a, Color b) {
    for (int i = 0; i < W; i++) span(i, 0, W - 1, rgb(mix(a, b, i * 256 / 359)));
}
void oval(int x, int y, int rx, int ry, Color c) {
    if (rx <= 0 || ry <= 0) return;
    Pixel color = rgb(c);
    for (int j = 0; j < ry; ++j) {
        float w = rx * sqrtf((float)(ry * ry - j * j) / (ry * ry));
        int r = (int)w, aa = (int)((w - r) * 255);
        for (int t = 0; t < (j ? 2 : 1); t++) {
            int row = y + (t ? -j : j);
            span(row, x - r + 1, x + r - 1, color);
            tint(x - r, row, c, aa);
            tint(x + r, row, c, aa);
        }
    }
}
void line(int x, int y, int a, int b, int r, Color c) {
    int dx = a - x, dy = b - y, steps = max2(absi(dx), absi(dy));
    if (!steps) {
        dot(x, y, r, c);
        return;
    }
    if (r <= 1) {
        for (int k = 0; k <= steps; k++) {
            int px = x * 256 + dx * k * 256 / steps, py = y * 256 + dy * k * 256 / steps;
            int fx = px & 255, fy = py & 255;
            tint(px >> 8, py >> 8, c, (256 - fx) * (256 - fy) / 256);
            tint((px >> 8) + 1, py >> 8, c, fx * (256 - fy) / 256);
            tint(px >> 8, (py >> 8) + 1, c, (256 - fx) * fy / 256);
        }
        return;
    }
    for (int i = 0; i <= steps; i++)
        dot(x + rnd((float)dx * i / steps), y + rnd((float)dy * i / steps), r, c);
}
void curve(int x, int y, int u, int v, int a, int b, int r, Color c) {
    int px = x, py = y;
    for (int i = 1; i <= 20; i++) {
        int t = 20 - i;
        int nx = (t * t * x + 2 * t * i * u + i * i * a + 200) / 400;
        int ny = (t * t * y + 2 * t * i * v + i * i * b + 200) / 400;
        line(px, py, nx, ny, r, c);
        px = nx;
        py = ny;
    }
}
void box(int x, int y, int w, int h, int r, Color c) {
    r = min2(r, min2(w, h) / 2);
    for (int j = -h / 2; j < (h + 1) / 2; j++) {
        int d = max2(0, absi(j) - h / 2 + r);
        int cut = r - rnd(sqrtf((float)(r * r - d * d)));
        span(y + j, x - w / 2 + cut, x + (w - 1) / 2 - cut, rgb(c));
    }
}
void ring(int x, int y, int radius, int thick, Color c) {
    int out = radius + thick, in = radius - thick;
    for (int j = -out; j <= out; j++) {
        int a = rnd(sqrtf((float)max2(0, out * out - j * j)));
        int b = rnd(sqrtf((float)max2(0, in * in - j * j)));
        span(y + j, x - a, x - b, rgb(c));
        span(y + j, x + b, x + a, rgb(c));
    }
}
void arc(int x, int y, int r, float a, float b, int t, Color c) {
    if (b <= a) return;
    int n = 1 + (int)((b - a) * r / max2(1, t / 2));
    for (int i = 0; i <= n; i++) {
        float k = a + (b - a) * i / n;
        dot(x + sx(r, k), y + sy(r, k), t, c);
    }
}
void star(int x, int y, int r, Color c) {
    for (int i = -r; i <= r; i++) {
        int w = 1 + sq(r - absi(i)) / (r + 1);
        span(y + i, x - w + 1, x + w - 1, rgb(c));
    }
}
void heart(int x, int y, int r, Color c) {
    dot(x - r / 2, y - r / 3, r * 3 / 5, c);
    dot(x + r / 2, y - r / 3, r * 3 / 5, c);
    for (int i = 0; i < r; i++) span(y + i, x - r + i, x + r - i, rgb(c));
}
