#ifndef SC_PHONE3D_PAINT_H
#define SC_PHONE3D_PAINT_H

#include "common.h"

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

// The tools to paint the textures of the 3D phone at runtime: colors, distances,
// SVG paths, and a canvas measured in millimeters

struct rgb {
    float r, g, b;
};

static inline float
clamp01(float v) {
    return fminf(1, fmaxf(0, v));
}

static inline float
smooth(float edge0, float edge1, float v) {
    float t = clamp01((v - edge0) / (edge1 - edge0));
    return t * t * (3 - 2 * t);
}

static inline struct rgb
mix(struct rgb a, struct rgb b, float t) {
    struct rgb c = {
        a.r + (b.r - a.r) * t,
        a.g + (b.g - a.g) * t,
        a.b + (b.b - a.b) * t,
    };
    return c;
}

// deterministic noise in [-1; 1]
static inline float
noise(uint32_t x, uint32_t y) {
    uint32_t h = x * 374761393u + y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h ^ (h >> 16)) & 0xFFFF) / 32767.5f - 1;
}

// noise interpolated between the points of a grid
static inline float
smooth_noise(float x, float y) {
    float fx = floorf(x);
    float fy = floorf(y);
    float tx = smooth(0, 1, x - fx);
    float ty = smooth(0, 1, y - fy);
    uint32_t ix = (int32_t) fx;
    uint32_t iy = (int32_t) fy;
    float top = noise(ix, iy) * (1 - tx) + noise(ix + 1, iy) * tx;
    float bottom = noise(ix, iy + 1) * (1 - tx) + noise(ix + 1, iy + 1) * tx;
    return top * (1 - ty) + bottom * ty;
}

static inline struct rgb
lighten(struct rgb c, float amount) {
    struct rgb result = {c.r + amount, c.g + amount, c.b + amount};
    return result;
}

static inline struct rgb
scale(struct rgb c, float factor) {
    struct rgb result = {c.r * factor, c.g * factor, c.b * factor};
    return result;
}

// signed distance to a rounded rectangle centered on (0, 0), negative inside
//
// It is exact for circular corners (power 2) and approximate for the others.
static inline float
get_rect_distance(float x, float y, float hw, float hh, float radius,
                  float power) {
    float qx = fabsf(x) - (hw - radius);
    float qy = fabsf(y) - (hh - radius);
    if (qx <= 0 || qy <= 0) {
        return fmaxf(qx, qy) - radius;
    }
    float r = power == 2 ? hypotf(qx, qy)
                         : powf(powf(qx, power) + powf(qy, power), 1 / power);
    return r - radius;
}

// a soft light spot, at (cx, cy) with radius r
static inline float
spot(float x, float y, float cx, float cy, float r) {
    float d = hypotf(x - cx, y - cy) / r;
    return d < 1 ? (1 - d * d) * (1 - d * d) : 0;
}

// a soft bump centered at 0, of half width about w
static inline float
bump(float d, float w) {
    return expf(-(d / w) * (d / w));
}

static inline void
add_light(struct rgb *color, float r, float g, float b, float amount) {
    color->r += r * amount;
    color->g += g * amount;
    color->b += b * amount;
}

// The optics of a camera: a stack of curved glasses, each one reflecting the
// lights of a studio in the color of its coating
struct sc_lens {
    float radius;
    struct rgb high; // reflected on the upper left side
    struct rgb low; // on the lower right side
};

// The color of a lens at (x, y) from its center, in millimeters, for pixels of
// the given size
struct rgb
sc_lens_get_color(const struct sc_lens *lens, float x, float y, float pixel);

#define SC_PATH_CAPACITY 1024

struct sc_path {
    int count;
    float x[SC_PATH_CAPACITY];
    float y[SC_PATH_CAPACITY];
    bool start[SC_PATH_CAPACITY]; // the first point of a closed contour
    float min_x, max_x, min_y, max_y;
};

// Parse an SVG path (M, m, L, l, H, h, V, v, C, c, S, s, Z and z commands)
void
sc_path_parse(struct sc_path *path, const char *d);

// Fill the path in a buffer of coverages (from 0 to 1), scaled to the given
// width and centered on (center_x, center_y), all in pixels
void
sc_path_fill(const struct sc_path *path, float *ink, int w, int h,
             float center_x, float center_y, float width);

// a rectangle, in millimeters
struct sc_box {
    float x0, y0, x1, y1;
};

// An image painted shape after shape, positions and sizes being in millimeters
struct sc_canvas {
    struct rgb *pixels;
    float *ink; // of the strokes being drawn
    int w, h;
    float density; // pixels per millimeter
    float left, top; // the position of its top left corner
    // if set, only what is in this rounded box is painted
    bool clipped;
    struct sc_box clip;
    float clip_radius;
};

bool
sc_canvas_init(struct sc_canvas *canvas, struct sc_box area, float density);

void
sc_canvas_destroy(struct sc_canvas *canvas);

// Paint every pixel, from its current color and its position
void
sc_canvas_apply(struct sc_canvas *canvas,
                struct rgb (*apply)(struct rgb color, float x, float y,
                                    const void *userdata),
                const void *userdata);

void
sc_canvas_set_clip(struct sc_canvas *canvas, struct sc_box box, float radius);

void
sc_canvas_reset_clip(struct sc_canvas *canvas);

void
sc_canvas_fill_box(struct sc_canvas *canvas, struct sc_box box, float radius,
                   struct rgb color, float alpha);

// the outline of a box, as a line of the given width centered on it
void
sc_canvas_draw_box(struct sc_canvas *canvas, struct sc_box box, float radius,
                   float width, struct rgb color, float alpha);

void
sc_canvas_fill_circle(struct sc_canvas *canvas, float x, float y, float radius,
                      struct rgb color, float alpha);

void
sc_canvas_draw_circle(struct sc_canvas *canvas, float x, float y, float radius,
                      float width, struct rgb color, float alpha);

void
sc_canvas_draw_line(struct sc_canvas *canvas, float x0, float y0, float x1,
                    float y1, float width, struct rgb color, float alpha);

// Parallel ribs filling a box: horizontal ones, or vertical ones
void
sc_canvas_draw_ribs(struct sc_canvas *canvas, struct sc_box box, float radius,
                    float pitch, bool vertical, float amount);

// Multiply the colors by a factor in a box, and less and less around it
void
sc_canvas_shade_box(struct sc_canvas *canvas, struct sc_box box, float radius,
                    float blur, float factor);

// Add light in a soft spot
void
sc_canvas_add_spot(struct sc_canvas *canvas, float x, float y, float radius,
                   struct rgb light);

// Add light along a circle, around an angle (in degrees, 0 being on the right
// and 90 at the bottom), the more focused the higher the power
void
sc_canvas_add_arc(struct sc_canvas *canvas, float x, float y, float radius,
                  float width, float angle, float power, struct rgb light);

void
sc_canvas_draw_lens(struct sc_canvas *canvas, float x, float y,
                    const struct sc_lens *lens);

// How a drawing is placed: its origin, the size of its units in both directions,
// and the angle it is turned by, in degrees (-90 to read it from the bottom to
// the top)
struct sc_placement {
    float x, y;
    float scale_x, scale_y;
    float slant; // of the vertical lines, for italics
    float angle;
};

// Draw the lines of an SVG path with a pen of the given width. Their ends are
// flat, or round.
void
sc_canvas_draw_path(struct sc_canvas *canvas, const char *d,
                    const struct sc_placement *at, float width, bool round,
                    struct rgb color, float alpha);

// Draw a text in capitals of 4 x 6 units, advancing by so many units for each
// character. The origin is the top left corner of the first one.
void
sc_canvas_draw_text(struct sc_canvas *canvas, const char *text,
                    const struct sc_placement *at, float advance, float width,
                    struct rgb color, float alpha);

#endif
