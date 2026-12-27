#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <math.h>

#define W 360
#define PI 3.14159265f
#define TAU (2 * PI)
typedef uint32_t Color;
typedef uint16_t Pixel;
typedef struct {
    int x, y, sx, sy;  // Current contact and where it started, 360×360.
    uint32_t now, held;
    int distance2;
    bool pressed, down, released, cancel;
} Input;

void step(Input e);
void draw(uint32_t now);
void frame(Pixel *screen, uint32_t now, int down, int x, int y);
static inline int min2(int a, int b) {
    return a < b ? a : b;
}
static inline int max2(int a, int b) {
    return a > b ? a : b;
}
static inline int clamp(int n, int a, int b) {
    return max2(a, min2(n, b));
}
static inline int absi(int n) {
    return n < 0 ? -n : n;
}
static inline int sq(int n) {
    return n * n;
}
static inline bool hit(int x, int y, int cx, int cy, int r) {
    return sq(x - cx) + sq(y - cy) <= r * r;
}
static inline bool inside(int x, int y, int cx, int cy, int w, int h) {
    return 2 * absi(x - cx) <= w && 2 * absi(y - cy) <= h;
}
static inline bool tap(Input e) {
    return e.released && e.distance2 < 18 * 18;
}
static inline int rnd(float n) {
    return (int)(n + (n < 0 ? -.5f : .5f));
}
static inline int sx(int r, float a) {
    return rnd(r * sinf(a));
}
static inline int sy(int r, float a) {
    return -rnd(r * cosf(a));
}
void fill(Color color);
void gradient(Color top, Color bottom);
Color mix(Color a, Color b, int amount);
void oval(int cx, int cy, int rx, int ry, Color c);
static inline void dot(int x, int y, int r, Color c) {
    oval(x, y, r, r, c);
}
void line(int x0, int y0, int x1, int y1, int r, Color c);
void curve(int x, int y, int u, int v, int a, int b, int r, Color c);
void box(int x, int y, int w, int h, int r, Color c);  // centered
void ring(int x, int y, int radius, int thick, Color c);
void arc(int x, int y, int radius, float start, float end, int thick, Color c);
void star(int x, int y, int r, Color c);
void heart(int x, int y, int r, Color c);
