#include "phone3d_backs.h"

#include <assert.h>
#include <math.h>
#include <stddef.h>

#include "phone3d_paint.h"
#include "phone3d_skin.h"

static const struct sc_phone3d_disc XIAOMI_DISC = {37.6f, 38.f, 28.5f};
static const struct sc_phone3d_disc VIVO_DISC = {38.4f, 37.f, 29.5f};
static const struct sc_phone3d_disc OPPO_DISC = {38.5f, 39.4f, 29.7f};

const struct sc_phone3d_disc *
sc_phone3d_backs_get_disc(const struct sc_phone3d_model *model) {
    switch (model->style) {
        case SC_PHONE3D_STYLE_XIAOMI:
            return &XIAOMI_DISC;
        case SC_PHONE3D_STYLE_VIVO:
            return &VIVO_DISC;
        case SC_PHONE3D_STYLE_OPPO:
            return &OPPO_DISC;
        default:
            return NULL;
    }
}

static inline struct rgb
rgb(float r, float g, float b) {
    struct rgb c = {r, g, b};
    return c;
}

static inline struct rgb
gray(float v) {
    return rgb(v, v, v);
}

static inline struct sc_box
box(float x0, float y0, float x1, float y1) {
    struct sc_box b = {x0, y0, x1, y1};
    return b;
}

static inline struct sc_box
box_around(float x, float y, float half_width, float half_height) {
    return box(x - half_width, y - half_height, x + half_width,
               y + half_height);
}

// a text or a drawing read from the bottom to the top
static inline struct sc_placement
turned(float x, float y, float scale_x, float scale_y) {
    struct sc_placement at = {x, y, scale_x, scale_y, 0, -90};
    return at;
}

static inline struct sc_placement
upright(float x, float y, float scale_x, float scale_y) {
    struct sc_placement at = {x, y, scale_x, scale_y, 0, 0};
    return at;
}

struct nearest {
    float first; // the squares of the distances to the two closest points
    float second;
};

static inline void
add_distance(struct nearest *nearest, float dx, float dy) {
    float d = dx * dx + dy * dy;
    if (d < nearest->first) {
        nearest->second = nearest->first;
        nearest->first = d;
    } else if (d < nearest->second) {
        nearest->second = d;
    }
}

static inline float
get_leather_height(const struct nearest *nearest) {
    return smooth(0, 0.35f, sqrtf(nearest->second) - sqrtf(nearest->first));
}

// Leather: pebbles of irregular shapes, drawn out in a direction and separated by
// deep creases. The light comes from the top left. Return a value from -1 (in the
// shade) to 1 (in the light).
static float
get_leather_light(float x, float y, float size) {
    // the distance to the closest points of a disturbed grid
    float along = (0.87f * x - 0.50f * y) / (1.25f * size);
    float across = (0.50f * x + 0.87f * y) / (0.85f * size);
    along += 0.45f * smooth_noise(0.9f * along + 7, 0.9f * across);
    across += 0.45f * smooth_noise(0.9f * along, 0.9f * across + 31);
    float cx = floorf(along);
    float cy = floorf(across);

    // here, and a little towards the light
    struct nearest here = {9, 9};
    struct nearest lit = {9, 9};
    for (int j = -1; j <= 1; ++j) {
        for (int i = -1; i <= 1; ++i) {
            uint32_t ix = (int32_t) (cx + i);
            uint32_t iy = (int32_t) (cy + j);
            float dx = cx + i + 0.5f + 0.40f * noise(ix, iy) - along;
            float dy = cy + j + 0.5f + 0.40f * noise(ix + 91, iy + 57) - across;
            add_distance(&here, dx, dy);
            add_distance(&lit, dx + 0.05f, dy + 0.20f);
        }
    }
    float height = get_leather_height(&here);
    float slope = height - get_leather_height(&lit);
    // the edge facing the light shines, the crease behind it is dark
    float light = slope > 0 ? 1.3f * slope * slope + 0.4f * slope
                            : 0.7f * slope;
    light -= 0.5f * (1 - height);
    light += 0.12f * smooth_noise(5 * along, 5 * across); // the pores
    return fmaxf(-1, fminf(1, light));
}

// the leather in color: a dark one shines on the edges of its pebbles only
static struct rgb
add_leather(struct rgb color, float light, float shine) {
    return light > 0 ? lighten(color, light * (shine + 0.6f * color.r))
                     : scale(color, 1 + 0.72f * light);
}

// nothing has to be painted under the glass over the cameras
static inline bool
is_under_disc(const struct sc_phone3d_disc *disc, float x, float y) {
    return hypotf(x - disc->left, y - disc->top) < disc->radius - 2;
}

// How the back swells around the ring of the cameras: lit at the top left, and in
// the shade of the cameras at the bottom right
struct swelling {
    float light; // added
    float outer; // radius of the lit part
    float shade; // strength of the shade against the ring
    float darkest; // its limit
    float fall; // the distance on which it fades
    float spread; // the lower, the farther it goes around the ring
};

static struct rgb
add_swelling(struct rgb color, const struct sc_phone3d_disc *disc, float x,
             float y, const struct swelling *swelling) {
    float dx = x - disc->left;
    float dy = y - disc->top;
    float r = hypotf(dx, dy);
    if (r > 60 || r < 25) {
        // too far, or under the cameras
        return color;
    }
    float facing = -(dx + dy) / (r * 1.41421f);
    if (facing > 0) {
        float near = 1 - smooth(30.8f, swelling->outer, r);
        return lighten(color, swelling->light * near * powf(facing, 3));
    }
    float shade = swelling->shade * expf(-(r - 30.8f) / swelling->fall);
    shade = fminf(swelling->darkest, shade) * (1 - smooth(45, 60, r));
    shade *= powf(-facing, swelling->spread) * smooth(0, 0.3f, -facing);
    return scale(color, 1 - shade);
}

static struct rgb
get_gradient(const struct sc_phone3d_model *model, float x, float y) {
    SDL_FColor c =
        sc_phone3d_skin_get_back_color(model, x / (2 * model->half_width),
                                       y / (2 * model->half_height));
    return rgb(255 * c.r, 255 * c.g, 255 * c.b);
}

// The printed ring and the dark seat around a recessed lens.
static void
paint_lens_seat(struct sc_canvas *canvas, float x, float y, float ring,
                float well) {
    sc_canvas_draw_circle(canvas, x, y, ring, 0.22f, gray(38), 0.75f);
    sc_canvas_fill_circle(canvas, x, y, well, gray(9), 1);
    sc_canvas_draw_circle(canvas, x, y, well, 0.12f, gray(4), 0.8f);
}

// ---------------------------------------------------------------------------
// Nothing Phone (3): the parts under its clear glass

// the gray of a part, on the white phone or on the black one
static struct rgb
get_tone(const struct sc_phone3d_model *model, float white, float black) {
    if (model->back_colors[0][0] > 128) {
        return rgb(white, white, white - 1);
    }
    return rgb(black, black, black + 5);
}

// a flat part, separated from the others by a thin line
static void
draw_part(struct sc_canvas *canvas, struct sc_box b, float radius,
          struct rgb color) {
    // its shadow falls on the bottom right, and its edge catches the light
    struct sc_box below = {b.x0 + 0.25f, b.y0 + 0.25f, b.x1 + 0.3f, b.y1 + 0.3f};
    sc_canvas_shade_box(canvas, below, radius, 0.45f, 0.72f);
    sc_canvas_fill_box(canvas, b, radius, color, 1);
    sc_canvas_draw_box(canvas, b, radius, 0.16f, scale(color, 0.66f), 0.9f);
    struct sc_box edge = {b.x0 + 0.2f, b.y0 + 0.2f, b.x1 - 0.2f, b.y1 - 0.2f};
    sc_canvas_draw_box(canvas, edge, radius, 0.14f, lighten(color, 14), 0.6f);
}

static void
draw_screw(struct sc_canvas *canvas, const struct sc_phone3d_model *model,
           float x, float y) {
    struct rgb color = get_tone(model, 142, 38);
    sc_canvas_shade_box(canvas, box_around(x, y, 1.55f, 1.55f), 1.55f, 0.5f,
                        0.80f);
    sc_canvas_fill_circle(canvas, x, y, 1.55f, gray(22), 1);
    sc_canvas_fill_circle(canvas, x, y, 1.40f, color, 1);
    sc_canvas_add_arc(canvas, x, y, 1.0f, 0.35f, 225, 1.5f, gray(46));
    sc_canvas_add_arc(canvas, x, y, 1.0f, 0.35f, 45, 1.5f, gray(-24));
    // its slots
    for (int i = 0; i < 3; ++i) {
        float a = (0.35f + 2 * i / 3.f) * 3.14159265f;
        sc_canvas_draw_line(canvas, x, y, x + 0.85f * cosf(a),
                            y + 0.85f * sinf(a), 0.30f, gray(20), 0.9f);
    }
}

// a grid of small holes
static void
draw_dots(struct sc_canvas *canvas, struct sc_box b, float pitch, float radius,
          struct rgb color) {
    for (float y = b.y0 + pitch / 2; y < b.y1; y += pitch) {
        for (float x = b.x0 + pitch / 2; x < b.x1; x += pitch) {
            sc_canvas_fill_circle(canvas, x, y, radius, color, 1);
        }
    }
}

static void
draw_hatches(struct sc_canvas *canvas, struct sc_box b, float pitch,
             struct rgb color) {
    float h = b.y1 - b.y0;
    sc_canvas_set_clip(canvas, b, 0);
    for (float x = b.x0 - h; x < b.x1; x += pitch) {
        sc_canvas_draw_line(canvas, x, b.y1, x + h, b.y0, 0.16f, color, 0.9f);
    }
    sc_canvas_reset_clip(canvas);
}

#define GLYPH_ROWS 25

// the round display made of 489 LEDs, showing the level of a sound
static void
draw_glyph_matrix(struct sc_canvas *canvas) {
    static const int widths[GLYPH_ROWS] = {
        7, 11, 15, 17, 19, 21, 21, 23, 23, 25, 25, 25, 25, 25, 25, 25, 23, 23,
        21, 21, 19, 17, 15, 11, 7,
    };
    // the first and the last lit rows of each column, from the middle one
    static const int levels[GLYPH_ROWS][2] = {
        {0, 0}, {0, 0}, {0, 0}, {-1, 1}, {0, 0}, {-1, 0}, {0, 1}, {0, 3},
        {0, 6}, {-5, 3}, {-2, 2}, {-1, 3}, {0, 0}, {-3, 1}, {-2, 0}, {-1, 0},
        {-5, 1}, {-1, 3}, {-3, 1}, {-1, 3}, {-2, 0}, {0, 0}, {0, 0}, {0, 0},
        {0, 0},
    };
    const float x0 = 60.55f;
    const float y0 = 15.2f;
    sc_canvas_shade_box(canvas, box_around(x0, y0, 10.9f, 10.9f), 10.9f, 0.7f,
                        0.86f);
    sc_canvas_fill_circle(canvas, x0, y0, 10.9f, gray(13), 1);
    sc_canvas_add_arc(canvas, x0, y0, 10.75f, 0.10f, 225, 1, gray(60));
    sc_canvas_fill_circle(canvas, x0, y0, 10.3f, gray(9), 1);
    sc_canvas_draw_circle(canvas, x0, y0, 10.3f, 0.12f, gray(30), 0.8f);

    const float pitch = 0.755f;
    for (int row = 0; row < GLYPH_ROWS; ++row) {
        int first = (GLYPH_ROWS - widths[row]) / 2;
        for (int col = first; col < first + widths[row]; ++col) {
            int level = row - GLYPH_ROWS / 2;
            bool lit = level >= levels[col][0] && level <= levels[col][1];
            float x = 60.5f + (col - GLYPH_ROWS / 2) * pitch;
            float y = 15.45f + level * pitch;
            sc_canvas_fill_box(canvas, box_around(x, y, 0.3f, 0.3f), 0.06f,
                               gray(lit ? 252 : 40), 1);
            if (lit) {
                sc_canvas_add_spot(canvas, x, y, 0.85f, rgb(62, 58, 52));
            }
        }
    }
}

// the plate at the top, with the flash and the display
static void
draw_nothing_top(struct sc_canvas *canvas,
                 const struct sc_phone3d_model *model) {
    draw_part(canvas, box(2, 2, 49.55f, 27.2f), 0, get_tone(model, 223, 48));
    draw_part(canvas, box(49.55f, 2, 74, 27.2f), 0, get_tone(model, 228, 61));

    // ribs in the corner, and behind the display
    struct sc_box corner = box(3.85f, 3.6f, 23, 13.2f);
    sc_canvas_fill_box(canvas, corner, 0, get_tone(model, 216, 62), 1);
    sc_canvas_draw_ribs(canvas, corner, 0, 0.42f, false, 7);
    sc_canvas_draw_ribs(canvas, box(49.8f, 3.6f, 71.8f, 27), 0, 0.42f, false, 4);

    // the swoosh, from the microphone to the camera below
    struct rgb swoosh = get_tone(model, 208, 41);
    float dx = 6.2f * 0.7071f;
    sc_canvas_draw_line(canvas, 18.2f, 10, 10.4f, 17.5f, 12.4f, swoosh, 1);
    sc_canvas_shade_box(canvas, box_around(18.2f, 10, 6, 6), 6, 0.5f, 0.95f);
    sc_canvas_fill_circle(canvas, 18.2f, 10, 6.2f, swoosh, 1);
    sc_canvas_add_arc(canvas, 18.2f, 10, 6.15f, 0.10f, -45, 0.7f, gray(16));
    sc_canvas_draw_line(canvas, 18.2f + dx, 10 + dx, 10.4f + 6.7f * 0.7071f,
                        17.5f + 6.7f * 0.7071f, 0.12f, scale(swoosh, 0.85f), 1);
    sc_canvas_fill_circle(canvas, 18.2f, 9.9f, 3.1f, get_tone(model, 226, 60),
                          1);
    sc_canvas_draw_circle(canvas, 18.2f, 9.9f, 3.1f, 0.12f,
                          scale(swoosh, 0.9f), 1);
    sc_canvas_fill_circle(canvas, 18.15f, 9.95f, 0.87f, get_tone(model, 158, 22),
                          1);

    draw_screw(canvas, model, 7.2f, 7.45f);
    draw_screw(canvas, model, 26.8f, 5.75f);
    draw_screw(canvas, model, 69.9f, 5.9f);
    draw_part(canvas, box(3.9f, 24.7f, 5.6f, 27), 0.3f,
              get_tone(model, 212, 60));
    struct sc_box notch = box_around(23.6f, 25.75f, 2.5f, 0.75f);
    sc_canvas_shade_box(canvas, notch, 0.75f, 0.4f, 0.8f);
    sc_canvas_fill_box(canvas, notch, 0.75f, get_tone(model, 226, 56), 1);
    sc_canvas_draw_box(canvas, notch, 0.75f, 0.16f, get_tone(model, 92, 14), 1);

    // the disc of the flash, with a ribbed crescent in its lower part
    const float x = 37.7f;
    const float y = 15.2f;
    struct rgb disc = get_tone(model, 234, 63);
    sc_canvas_shade_box(canvas, box_around(x + 0.4f, y + 0.4f, 10.4f, 10.4f),
                        10.4f, 0.9f, 0.88f);
    sc_canvas_fill_circle(canvas, x, y, 10.4f, disc, 1);
    sc_canvas_add_arc(canvas, x, y, 10.25f, 0.13f, 225, 0.7f, gray(16));
    struct rgb groove = get_tone(model, 217, 47);
    sc_canvas_set_clip(canvas, box(x - 11, 15.3f, x + 11, 26), 0);
    sc_canvas_draw_circle(canvas, x, y, 9.25f, 2.1f, groove, 1);
    for (int i = 0; i < 5; ++i) {
        sc_canvas_draw_circle(canvas, x, y, 8.45f + 0.4f * i, 0.13f,
                              scale(groove, 0.88f), 1);
    }
    sc_canvas_reset_clip(canvas);
    for (int side = -1; side <= 1; side += 2) {
        // its ends are steps
        sc_canvas_draw_line(canvas, x + side * 8.2f, 15.3f, x + side * 10.3f,
                            15.3f, 0.16f, scale(groove, 0.72f), 1);
    }
    sc_canvas_set_clip(canvas, box(x - 11, 15.3f, x + 11, 26), 0);
    sc_canvas_draw_circle(canvas, x, y, 8.2f, 0.16f, scale(groove, 0.78f), 1);
    sc_canvas_reset_clip(canvas);
    sc_canvas_draw_circle(canvas, x, y, 2.4f, 0.16f, scale(disc, 0.8f), 1);
    sc_canvas_fill_circle(canvas, x, y, 2.35f, get_tone(model, 206, 150), 1);
    for (int i = 0; i < 2; ++i) {
        sc_canvas_add_arc(canvas, x, y, 1.4f, 0.8f, 150 + 180 * i, 6,
                          gray(26));
        sc_canvas_add_arc(canvas, x, y, 1.4f, 0.8f, 60 + 180 * i, 6, gray(-24));
        sc_canvas_add_spot(canvas, x - 0.55f + 1.1f * i, y, 0.8f,
                           rgb(24, -8, -52));
    }

    draw_glyph_matrix(canvas);
}

// the coil in the middle, and the round parts below it on the right
static void
draw_nothing_right(struct sc_canvas *canvas,
                   const struct sc_phone3d_model *model) {
    draw_part(canvas, box(49, 27.2f, 74, 159), 0, get_tone(model, 223, 51));

    // a dotted plate, partly under the coil
    struct rgb plate = get_tone(model, 221, 67);
    sc_canvas_fill_box(canvas, box(59.2f, 27.7f, 71.7f, 40.3f), 0, plate, 1);
    draw_dots(canvas, box(59.4f, 27.9f, 71.7f, 40.1f), 0.55f, 0.14f,
              scale(plate, 0.80f));
    sc_canvas_draw_box(canvas, box(59.2f, 27.7f, 73, 40.3f), 0, 0.14f,
                       scale(plate, 0.8f), 1);

    // half of a spiral, cut by the middle column
    struct rgb coil = get_tone(model, 231, 73);
    struct rgb line = scale(coil, model->back_colors[0][0] > 128 ? 0.80f
                                                                 : 0.55f);
    sc_canvas_set_clip(canvas, box(49.1f, 27.4f, 71.75f, 73), 0);
    sc_canvas_shade_box(canvas, box_around(49.5f, 50, 22.3f, 22.3f), 22.3f,
                        0.5f, 0.92f);
    sc_canvas_fill_circle(canvas, 49.5f, 50, 22.3f, coil, 1);
    for (float r = 1; r < 22.2f; r += 0.5f) {
        // each groove is dark, beside a rib in the light
        sc_canvas_draw_circle(canvas, 49.5f, 50, r, 0.2f, line, 0.9f);
        sc_canvas_draw_circle(canvas, 49.5f, 50, r + 0.22f, 0.12f,
                              lighten(coil, 14), 0.8f);
    }
    sc_canvas_fill_box(canvas, box(49, 49.75f, 60.8f, 50.45f), 0, coil, 1);
    sc_canvas_draw_line(canvas, 49, 49.8f, 60.8f, 49.8f, 0.14f,
                        scale(coil, 0.72f), 1);
    // its light, as on a disc
    sc_canvas_add_arc(canvas, 49.5f, 50, 13, 8, -35, 10, gray(12));
    sc_canvas_add_arc(canvas, 49.5f, 50, 13, 8, 45, 10, gray(-10));

    sc_canvas_draw_circle(canvas, 49.5f, 50, 22.3f, 0.16f, scale(coil, 0.7f),
                          0.8f);
    sc_canvas_reset_clip(canvas);
    draw_part(canvas, box(65.6f, 28.2f, 71.1f, 33.7f), 0.8f,
              get_tone(model, 226, 48));
    sc_canvas_fill_circle(canvas, 68.3f, 31, 0.85f, get_tone(model, 150, 20),
                          1);

    struct rgb seam = scale(get_tone(model, 223, 51), 0.82f);
    sc_canvas_draw_line(canvas, 57.3f, 71.5f, 57.3f, 95, 0.14f, seam, 1);
    draw_part(canvas, box(57.4f, 81.9f, 71.65f, 95.9f), 0.4f,
              get_tone(model, 215, 49));
    draw_part(canvas, box(63.4f, 80.8f, 65.7f, 81.9f), 0.1f,
              get_tone(model, 208, 60));

    // two large discs, and a ring
    sc_canvas_shade_box(canvas, box_around(65, 75.3f, 5.9f, 5.9f), 5.9f, 1.3f,
                        0.78f);
    struct rgb disc = get_tone(model, 231, 73);
    sc_canvas_fill_circle(canvas, 64.65f, 74.8f, 6.05f, disc, 1);
    sc_canvas_add_arc(canvas, 64.65f, 74.8f, 5.9f, 0.14f, 225, 0.8f, gray(18));
    sc_canvas_draw_circle(canvas, 70.15f, 66.7f, 1.2f, 0.45f,
                          get_tone(model, 205, 68), 1);
    disc = get_tone(model, 218, 39);
    sc_canvas_fill_circle(canvas, 64.6f, 88.8f, 6.3f, disc, 1);
    sc_canvas_draw_circle(canvas, 64.6f, 88.8f, 6.3f, 0.16f, scale(disc, 0.8f),
                          1);
    static const float slots[][2] = {{60.55f, 84.9f}, {68.35f, 92.7f}};
    for (int i = 0; i < 2; ++i) {
        sc_canvas_draw_line(canvas, slots[i][0] - 0.6f, slots[i][1] + 0.6f,
                            slots[i][0] + 0.6f, slots[i][1] - 0.6f, 1.3f,
                            get_tone(model, 200, 68), 1);
    }
    sc_canvas_draw_line(canvas, 57.4f, 95.6f, 56.4f, 97, 1.8f,
                        get_tone(model, 215, 49), 1);
    sc_canvas_draw_circle(canvas, 56.4f, 97, 0.9f, 0.3f,
                          get_tone(model, 200, 68), 1);

    // the slot of the key
    draw_part(canvas, box(68.75f, 98.4f, 74, 124.7f), 2.2f,
              get_tone(model, 216, 68));
}

// the plates and the texts at the bottom right
static void
draw_nothing_labels(struct sc_canvas *canvas,
                    const struct sc_phone3d_model *model) {
    draw_part(canvas, box(57.05f, 127.3f, 74, 159), 0, get_tone(model, 214, 54));

    // an outline map
    struct sc_box map = box(57.05f, 127.3f, 67.2f, 137.8f);
    struct rgb color = get_tone(model, 231, 44);
    struct rgb line = get_tone(model, 208, 74);
    sc_canvas_fill_box(canvas, map, 0, color, 1);
    sc_canvas_set_clip(canvas, map, 0);
    for (int i = 0; i < 11; ++i) {
        sc_canvas_draw_circle(canvas, 60.4f, 126.6f, 1.6f + 0.95f * i, 0.13f,
                              line, 0.9f);
    }
    sc_canvas_reset_clip(canvas);
    draw_hatches(canvas, box(57.05f, 127.3f, 60, 130.3f), 0.6f, line);
    sc_canvas_draw_circle(canvas, 70.2f, 130.2f, 0.85f, 0.35f,
                          get_tone(model, 196, 74), 1);

    // the bump of the middle plate
    sc_canvas_set_clip(canvas, box(50, 137, 57.05f, 152), 0);
    sc_canvas_fill_circle(canvas, 60.65f, 144.9f, 6.4f,
                          get_tone(model, 214, 54), 1);
    sc_canvas_draw_circle(canvas, 60.65f, 144.9f, 6.4f, 0.14f,
                          get_tone(model, 186, 36), 1);
    sc_canvas_reset_clip(canvas);

    struct rgb ink = get_tone(model, 30, 14);
    static const struct {
        const char *text;
        float x;
        float height;
        float end; // it starts at 139.4
    } texts[] = {
        {"phone (3)", 62.1f, 0.9f, 133.4f},
        {"MODEL: A024", 63.55f, 0.9f, 131.5f},
        {"NOTHING TECHNOLOGY LIMITED", 64.95f, 0.9f, 119.3f},
        {"LONDON, ENGLAND", 66.25f, 0.9f, 127.7f},
    };
    for (int i = 0; i < 4; ++i) {
        int count = 0;
        while (texts[i].text[count]) {
            ++count;
        }
        float unit = (139.4f - texts[i].end) / (count * 5.5f);
        struct sc_placement at =
            turned(texts[i].x, 139.4f, unit, texts[i].height / 6);
        sc_canvas_draw_text(canvas, texts[i].text, &at, 5.5f, 0.16f, ink, 0.9f);
    }

    // the crossed-out bin, lying on its side, and the CE mark
    sc_canvas_draw_line(canvas, 61.6f, 140, 67.6f, 146, 0.2f, ink, 0.9f);
    sc_canvas_draw_line(canvas, 67.6f, 140, 61.6f, 146, 0.2f, ink, 0.9f);
    sc_canvas_draw_line(canvas, 63.1f, 140.6f, 63.1f, 145.4f, 0.25f, ink, 0.9f);
    sc_canvas_draw_line(canvas, 63.1f, 141.1f, 66.6f, 141.6f, 0.2f, ink, 0.9f);
    sc_canvas_draw_line(canvas, 63.1f, 144.9f, 66.6f, 144.4f, 0.2f, ink, 0.9f);
    sc_canvas_draw_line(canvas, 66.6f, 141.6f, 66.6f, 144.4f, 0.2f, ink, 0.9f);
    static const char ce[] =
        "M3 .2 C-.9 .2 -.9 4.8 3 4.8 M6.8 .2 C2.9 .2 2.9 4.8 6.8 4.8"
        "M4.2 2.5 H6.3";
    struct sc_placement at = turned(62.1f, 153, 1, 1);
    // only its outline is printed
    sc_canvas_draw_path(canvas, ce, &at, 0.85f, false, ink, 1);
    sc_canvas_draw_path(canvas, ce, &at, 0.55f, false, get_tone(model, 214, 54),
                        1);
}

// the columns on the left and in the middle
static void
draw_nothing_left(struct sc_canvas *canvas,
                  const struct sc_phone3d_model *model) {
    static const struct {
        float bottom;
        float white;
        float black;
    } bands[] = {
        {50, 204, 43}, {72.5f, 212, 44}, {95, 218, 51}, {117.2f, 223, 55},
        {139.5f, 227, 62}, {159, 230, 70},
    };
    // the shade between the columns
    sc_canvas_fill_box(canvas, box(0, 0, 80, 165), 0, get_tone(model, 132, 16),
                       1);
    float top = 27.2f;
    for (int i = 0; i < 6; ++i) {
        draw_part(canvas, box(2, top, 26.3f, bands[i].bottom), 0,
                  get_tone(model, bands[i].white, bands[i].black));
        top = bands[i].bottom;
    }

    // the column in the middle, with the plate of the main camera
    draw_part(canvas, box(26.55f, 50.05f, 49, 117.3f), 0,
              get_tone(model, 222, 50));
    draw_part(canvas, box(26.55f, 27.2f, 49, 50.05f), 0,
              get_tone(model, 223, 52));
    draw_part(canvas, box(26.55f, 117.3f, 49, 122.75f), 0,
              get_tone(model, 215, 62));
    struct rgb low = get_tone(model, 215, 47);
    draw_part(canvas, box(26.55f, 122.75f, 57.05f, 139.3f), 0, low);
    draw_part(canvas, box(26.55f, 139.3f, 57.05f, 159), 0,
              get_tone(model, 215, 60));

    // the red square
    bool white = model->back_colors[0][0] > 128;
    sc_canvas_fill_box(canvas, box(26.6f, 46, 30.6f, 50), 0.1f,
                       white ? rgb(159, 25, 32) : rgb(160, 26, 34), 1);
    sc_canvas_draw_box(canvas, box(26.6f, 46, 30.6f, 50), 0.1f, 0.12f,
                       rgb(110, 14, 20), 0.7f);

    // a tab, next to hatches
    struct rgb tab = get_tone(model, 200, 60);
    draw_hatches(canvas, box(3.9f, 62.2f, 8.2f, 68.6f), 0.6f, tab);
    sc_canvas_fill_circle(canvas, 7.8f, 62.2f, 1.8f, tab, 1);
    sc_canvas_draw_circle(canvas, 7.8f, 62.2f, 1.8f, 0.12f, scale(tab, 0.85f),
                          1);

    // the slot of the keys
    draw_part(canvas, box(2, 98.4f, 6.75f, 124.8f), 2.2f,
              get_tone(model, 216, 68));

    // "NOTHING" in dots, read from the bottom to the top
    static const char *const letters[][5] = {
        {"X...X", "XX..X", "X.X.X", "X..XX", "X...X"},
        {".XXX.", "X...X", "X...X", "X...X", ".XXX."},
        {"XXXXX", "..X..", "..X..", "..X..", "..X.."},
        {"X...X", "X...X", "XXXXX", "X...X", "X...X"},
        {"XXX..", ".X...", ".X...", ".X...", "XXX.."},
        {"X...X", "XX..X", "X.X.X", "X..XX", "X...X"},
        {".XXXX", "X....", "X..XX", "X...X", ".XXXX"},
    };
    static const float starts[] = {139.6f, 137.7f, 135.8f, 133.9f, 132.f,
                                   130.7f, 128.8f};
    struct rgb ink = get_tone(model, 36, 18);
    for (int k = 0; k < 7; ++k) {
        for (int i = 0; i < 25; ++i) {
            if (letters[k][i / 5][i % 5] == 'X') {
                float x = 6.8f + 0.48f * (i / 5);
                float y = starts[k] - 0.32f * (i % 5);
                // it is printed on the glass, above its shadow
                sc_canvas_fill_circle(canvas, x + 0.35f, y + 0.4f, 0.24f, ink,
                                      0.13f);
                sc_canvas_fill_circle(canvas, x, y, 0.17f, ink, 1);
            }
        }
    }

    // the connectors at the bottom
    for (int i = 0; i < 2; ++i) {
        float x = 29.3f + 3.8f * i;
        sc_canvas_fill_circle(canvas, x, 125.7f, 1.15f, get_tone(model, 222, 56),
                              1);
        sc_canvas_draw_circle(canvas, x, 125.7f, 1.15f, 0.13f,
                              get_tone(model, 150, 24), 1);
        sc_canvas_add_arc(canvas, x, 125.7f, 0.9f, 0.25f, 0, 1, gray(-10));
    }
    draw_hatches(canvas, box(46.5f, 123, 48.95f, 125.5f), 0.55f, tab);
    draw_part(canvas, box(24, 125, 26.6f, 126.4f), 0, get_tone(model, 208, 74));
    draw_part(canvas, box(22.6f, 123.4f, 24.3f, 128), 0.85f,
              get_tone(model, 214, 80));
    sc_canvas_fill_box(canvas, box_around(23.5f, 124.7f, 0.3f, 0.58f), 0.3f,
                       get_tone(model, 170, 30), 1);

    // the ribbed plate, held by screws
    struct sc_box ribbed = box(29, 141.8f, 46.4f, 159);
    draw_part(canvas, ribbed, 5, get_tone(model, 210, 61));
    sc_canvas_draw_ribs(canvas, ribbed, 5, 0.4f, false, 5);
    sc_canvas_draw_line(canvas, 39.8f, 146.2f, 42.8f, 146.2f, 3.1f,
                        get_tone(model, 215, 60), 1);
    draw_screw(canvas, model, 31.35f, 154.15f);
    draw_screw(canvas, model, 42.8f, 146.2f);
    sc_canvas_fill_circle(canvas, 44.3f, 154.2f, 1.4f, get_tone(model, 203, 47),
                          1);
    sc_canvas_draw_circle(canvas, 44.3f, 154.2f, 1.4f, 0.12f,
                          get_tone(model, 168, 28), 1);
    sc_canvas_draw_line(canvas, 35.3f, 153.9f, 40.2f, 153.9f, 0.5f,
                        get_tone(model, 188, 36), 1);
    draw_screw(canvas, model, 6.1f, 153.6f);
}

static struct rgb
apply_nothing_frame(struct rgb color, float x, float y, const void *userdata) {
    const struct sc_phone3d_model *model = userdata;
    // the clear glass over the metal around the parts
    float d = get_rect_distance(x - model->half_width, y - 80.225f, 33.95f,
                                76.625f, 6.5f, 2);
    struct rgb metal = get_gradient(model, x, y);
    color = mix(color, metal, smooth(-0.04f, 0.04f, d));
    float seam = scale(gray(1), 1 - 0.22f * bump(d, 0.10f)).r;
    return lighten(scale(color, seam), 7 * bump(d - 0.28f, 0.12f));
}

static void
paint_nothing(struct sc_canvas *canvas, const struct sc_phone3d_model *model) {
    draw_nothing_left(canvas, model);
    draw_nothing_right(canvas, model);
    draw_nothing_labels(canvas, model);
    draw_nothing_top(canvas, model);

    // the shadows of the cameras, long because they stand out of the glass
    static const float cameras[][3] = {
        {10.4f, 17.5f, 6.7f}, {14.95f, 38.6f, 7.3f}, {37.75f, 38.6f, 7.3f},
    };
    for (int i = 0; i < 3; ++i) {
        float r = cameras[i][2] - 0.3f;
        sc_canvas_shade_box(canvas, box_around(cameras[i][0] + 1.1f,
                                               cameras[i][1] + 1.2f, r, r),
                            r, 1.6f, 0.72f);
    }
    sc_canvas_apply(canvas, apply_nothing_frame, model);
}

// ---------------------------------------------------------------------------
// Xiaomi 15 Ultra

// the wordmark, 18.5 units long and 3.1 high
static const char XIAOMI_MARK[] =
    "M.2 0 L3 3.1 M3 0 L.2 3.1 M4.3 0 V3.1"
    "M5.8 .32 H7.2 C8 .32 8.1 .6 8.1 1.2 V3.1"
    "M8.1 1.42 H6.8 C6 1.42 5.85 1.7 5.85 2.1 C5.85 2.55 6 2.78 6.8 2.78 H8.1"
    "M10.5 .32 C9.6 .32 9.4 .6 9.4 1.55 C9.4 2.5 9.6 2.78 10.5 2.78"
    "C11.4 2.78 11.6 2.5 11.6 1.55 C11.6 .6 11.4 .32 10.5 .32"
    "C10.4 .32 10.4 .32 10.3 .33"
    "M12.9 3.1 V1.3 C12.9 .6 13.2 .32 13.8 .32 H15.7 C16.3 .32 16.6 .6 16.6 1.3"
    "V3.1 M14.75 .32 V3.1 M18.15 0 V3.1";

// "Ultra", handwritten, 6 units long and 1.7 high
static const char ULTRA_MARK[] =
    "M.1 .5 C.5 .1 .9 .1 .7 .7 C.5 1.3 .4 1.7 .9 1.6 C1.4 1.5 1.7 .7 1.9 .2"
    "C1.7 .8 1.5 1.6 1.9 1.6 C2.4 1.5 3 .5 2.9 .1 C2.6 0 2.2 1.5 2.5 1.6"
    "C2.9 1.6 3.3 .8 3.5 .2 C3.2 .9 3 1.6 3.3 1.6 C3.6 1.6 3.9 1.1 4.1 .8"
    "C4.3 .9 4.4 .9 4.6 .8 C4.4 1.2 4.3 1.6 4.6 1.6 C4.9 1.6 5.1 1 5.6 .8"
    "C5.1 .7 4.8 1.6 5.1 1.6 C5.4 1.6 5.6 1.1 5.8 .8 C5.6 1.3 5.5 1.6 5.9 1.5"
    "M2.8 .7 H4";

static struct rgb
apply_xiaomi(struct rgb color, float x, float y, const void *userdata) {
    const struct sc_phone3d_model *model = userdata;
    const struct sc_phone3d_disc *disc = &XIAOMI_DISC;
    color = get_gradient(model, x, y);
    struct swelling swelling = {60, 36, 1.2f, 0.85f, 8, 0.3f};
    if (model->finish != SC_PHONE3D_FINISH_SILK) {
        // the top right corner is in the dark
        color = scale(color, 1 - 0.55f * smooth(48, 74, x)
                                       * (1 - smooth(4, 40, y)));
    }
    if (model->finish == SC_PHONE3D_FINISH_LEATHER) {
        float leather = x < 20.8f || is_under_disc(disc, x, y)
                      ? 0 : get_leather_light(x, y, 0.78f);
        color = add_leather(color, leather, 34);
        // the metal beside it, up to the frame
        static const float stops[][4] = {
            {0, 200, 202, 209},   {12, 218, 220, 225},  {60, 196, 199, 206},
            {75, 180, 184, 191},  {90, 167, 170, 179},  {105, 152, 156, 166},
            {120, 139, 143, 154}, {135, 127, 131, 143}, {150, 104, 110, 121},
            {162, 34, 38, 46},
        };
        int i = 0;
        while (i < 8 && y > stops[i + 1][0]) {
            ++i;
        }
        const float *a = stops[i];
        const float *b = stops[i + 1];
        struct rgb metal = mix(rgb(a[1], a[2], a[3]), rgb(b[1], b[2], b[3]),
                               clamp01((y - a[0]) / (b[0] - a[0])));
        // darker in the corner, and along the ring
        metal = scale(metal, 1.02f - 0.21f * (1 - smooth(4, 14, x))
                                           * (1 - smooth(5, 20, y)));
        float r = hypotf(x - disc->left, y - disc->top);
        metal = scale(metal, 1 - 0.24f * (1 - smooth(31, 35, r))
                                       * smooth(28, 40, y));
        float edge = x - 20.9f;
        color = mix(metal, color, smooth(-0.05f, 0.05f, edge));
        color = scale(color, 1 - 0.45f * bump(edge - 0.10f, 0.14f));
        swelling.light = x < 20.9f ? 24 : 48;
        swelling.shade = x < 20.9f ? 0.2f : 1.2f;
    } else if (model->finish == SC_PHONE3D_FINISH_SILK) {
        // Silk folded in long waves: each thread goes down to the left, steeper
        // near both edges.
        float t = (x - 38) / 38;
        float bend = 13 + 26 * (1 - smooth(60, 125, y));
        float thread = y + 17 * t + bend * t * t * t;
        float fold = 0.45f * smooth_noise(0.42f * thread, 0.02f * x)
                   + 0.60f * smooth_noise(1.7f * thread, 9 + 0.03f * x)
                   + 0.50f * smooth_noise(5.3f * thread, 40 + 0.05f * x);
        float amount = 13 * (0.25f + 0.75f * smooth(4, 50, x))
                          * (0.35f + 0.65f * smooth(50, 92, y + 0.5f * x));
        color = lighten(color, amount * fold - 0.12f * amount);
        color = lighten(color, 10 * (1 - smooth(5, 18, x)) * smooth(55, 90, y));
        // the wide shadow of the cameras
        swelling = (struct swelling) {20, 36, 0.93f, 0.72f, 8, 1.1f};
    } else {
        // lighter below the top edge
        color = lighten(color, 46 * (1 - smooth(1, 17, y))
                                  * (1 - 0.6f * smooth(40, 75, x)));
        // glass fiber, sparkling a little
        float fiber = smooth_noise(6 * x, 6 * y);
        color = lighten(color, 4 * fiber + 14 * smooth(0.45f, 0.9f, fiber));
    }
    return add_swelling(color, disc, x, y, &swelling);
}

static void
paint_xiaomi(struct sc_canvas *canvas, const struct sc_phone3d_model *model) {
    sc_canvas_apply(canvas, apply_xiaomi, model);
    bool leather = model->finish == SC_PHONE3D_FINISH_LEATHER;

    struct rgb ink = leather ? rgb(27, 28, 33)
                   : model->finish == SC_PHONE3D_FINISH_SILK ? gray(152)
                   : gray(112);
    struct sc_placement at = turned(leather ? 10 : 13.95f, 143.7f, 1.01f, 1);
    sc_canvas_draw_path(canvas, XIAOMI_MARK, &at, 0.68f, false, ink,
                        leather ? 1 : 0.9f);

    if (leather) {
        // the badge
        struct sc_box badge = box(7, 6.85f, 13.1f, 14.4f);
        sc_canvas_shade_box(canvas, badge, 1.6f, 0.4f, 0.75f);
        sc_canvas_fill_box(canvas, badge, 1.6f, rgb(25, 25, 28), 1);
        sc_canvas_draw_box(canvas, badge, 1.6f, 0.14f, gray(70), 0.7f);
        sc_canvas_draw_line(canvas, 11.2f, 7.9f, 11.2f, 13.5f, 0.6f,
                            rgb(222, 58, 46), 1);
        at = turned(8.1f, 13.6f, 0.96f, 1.12f);
        sc_canvas_draw_path(canvas, ULTRA_MARK, &at, 0.2f, true, gray(225), 1);
    }
}

static struct rgb
apply_xiaomi_disc(struct rgb color, float x, float y, const void *userdata) {
    (void) color;
    (void) userdata;
    float r = hypotf(x - XIAOMI_DISC.left, y - XIAOMI_DISC.top);
    float light = 8 + 11 * bump(r - 28.35f, 0.13f);
    return rgb(light, light, light + 2);
}

static void
paint_xiaomi_disc(struct sc_canvas *canvas) {
    sc_canvas_apply(canvas, apply_xiaomi_disc, NULL);

    // the badge of the lenses
    sc_canvas_draw_circle(canvas, 24.7f, 26.9f, 8.9f, 0.26f, gray(78), 0.9f);
    struct rgb white = gray(214);
    struct sc_placement at = turned(21.85f, 32, 0.402f, 0.41f);
    sc_canvas_draw_text(canvas, "LEICA", &at, 5.1f, 0.38f, white, 1);
    at = turned(25.45f, 32, 0.128f, 0.137f);
    sc_canvas_draw_text(canvas, "VARIO-SUMMILUX", &at, 5.5f, 0.14f, white, 0.8f);
    at = turned(26.6f, 32, 0.0895f, 0.137f);
    sc_canvas_draw_text(canvas, "1:1.63-2.6/14-100 ASPH.", &at, 4.8f, 0.13f,
                        white, 0.75f);

    // The folded camera's mounting ring and prism frame.
    sc_canvas_draw_circle(canvas, 50.2f, 26.9f, 8.9f, 0.26f, gray(46), 0.9f);
    struct sc_box prism = box_around(50.2f, 26.9f, 4.7f, 5.15f);
    sc_canvas_fill_box(canvas, prism, 0.7f, gray(5), 1);
    sc_canvas_draw_box(canvas, prism, 0.7f, 0.16f, gray(24), 0.9f);
    paint_lens_seat(canvas, 20.95f, 48.95f, 6.05f, 5.1f);
    paint_lens_seat(canvas, 41.1f, 48.95f, 6.05f, 4.3f);
    paint_lens_seat(canvas, 54.45f, 48.95f, 6.05f, 3.1f);

    // the flash
    struct sc_box flash = box_around(37.5f, 14, 2.8f, 1.35f);
    sc_canvas_fill_box(canvas, flash, 1.3f, gray(172), 1);
    sc_canvas_draw_box(canvas, flash, 1.3f, 0.16f, gray(214), 0.8f);
    for (int side = -1; side <= 1; side += 2) {
        float x = 37.5f + side * 1.35f;
        for (int k = 0; k < 4; ++k) {
            sc_canvas_add_arc(canvas, x, 14, 0.7f, 0.55f, 20 + 90 * k, 14,
                              gray(k & 1 ? -46 : 46));
        }
        sc_canvas_fill_circle(canvas, x, 14, 0.25f,
                              side < 0 ? rgb(214, 162, 130) : gray(196), 0.9f);
    }

    // the sensors and a microphone
    for (int i = 0; i < 2; ++i) {
        float y = i ? 50.4f : 47.7f;
        sc_canvas_fill_circle(canvas, 30.95f, y, 0.75f, gray(14), 1);
        sc_canvas_add_spot(canvas, 30.7f, y - 0.25f, 0.4f, gray(84));
        sc_canvas_add_spot(canvas, 31.25f, y + 0.25f, 0.4f, gray(56));
    }
    sc_canvas_draw_circle(canvas, 37.5f, 59.9f, 0.55f, 0.18f, gray(42), 1);
}

// ---------------------------------------------------------------------------
// vivo X300 Ultra

// the wordmark, 20.8 units long and 3.7 high, without the dot of its i
static const char VIVO_MARK[] =
    "M.35 .5 L2 2.75 C2.5 3.4 3.4 3.4 3.9 2.75 L5.55 .5"
    "M6.95 1.1 V3.25"
    "M8.35 .5 L10 2.75 C10.5 3.4 11.4 3.4 11.9 2.75 L13.55 .5"
    "M17.6 .5 C15.2 .5 14.75 .8 14.75 1.85 C14.75 2.9 15.2 3.2 17.6 3.2"
    "C20 3.2 20.4 2.9 20.4 1.85 C20.4 .8 20 .5 17.6 .5 C17.5 .5 17.4 .5 17.3 .5";

// a line through points given every 10 mm
static float
get_crest(const float *points, int count, float x) {
    float at = fminf(count - 1.001f, fmaxf(0, x / 10));
    int i = at;
    return points[i] + (at - i) * (points[i + 1] - points[i]);
}

// The mountains in relief of the white one: how dark the rock is at this point,
// between the snow fields, under the crest of a range and in the corner
static float
get_mountain_shade(float x, float y) {
    static const float range[] = {94, 92.6f, 90, 89.3f, 90.6f, 97.4f, 89, 85.4f,
                                  90};
    static const float corner[] = {170, 170, 165, 156, 143, 133, 123.5f, 114.5f,
                                   102};
    float rough = 1.6f * smooth_noise(0.45f * x, 3)
                + 0.8f * smooth_noise(1.3f * x, 9)
                + 0.4f * smooth_noise(3.7f * x, 21);

    // the rock shows through the snow in streaks going down to the right
    float along = 0.62f * x + 0.78f * y;
    float across = 0.78f * x - 0.62f * y;
    float rock = 0.50f * smooth_noise(0.42f * across, 0.17f * along)
               + 0.35f * smooth_noise(1.3f * across, 0.45f * along + 50)
               + 0.28f * smooth_noise(3.9f * across, 1.4f * along + 90);

    float below = y - get_crest(range, 9, x) - rough;
    float upper = smooth(-0.15f, 0.15f, below)
                * smooth(-0.10f, 0.02f, rock + 0.35f - 0.085f * below);
    below = y - get_crest(corner, 9, x) - rough;
    float lower = smooth(-0.15f, 0.15f, below)
                * smooth(-0.10f, 0.02f, rock + 0.34f);
    // elsewhere, faint slopes under the snow
    float slopes = 0.30f * smooth(0.18f, 0.42f, rock) * smooth(60, 78, y);
    return fmaxf(slopes, fmaxf(0.75f * upper, lower));
}

static struct rgb
apply_vivo(struct rgb color, float x, float y, const void *userdata) {
    const struct sc_phone3d_model *model = userdata;
    color = get_gradient(model, x, y);

    if (model->finish == SC_PHONE3D_FINISH_RELIEF) {
        // the white one is lit from its left side
        static const float stops[] = {253, 253, 250, 239, 226, 217, 203, 197};
        float at = clamp01(x / 76.81f) * 6.999f;
        int i = at;
        float light = stops[i] + (at - i) * (stops[i + 1] - stops[i]);
        color = scale(gray(light), 1 - 0.08f * smooth(105, 160, y));
    }
    if (model->finish == SC_PHONE3D_FINISH_RELIEF && y > 55 && y < 126.6f) {
        color = scale(color, 1 - 0.14f * get_mountain_shade(x, y));
    }

    if (model->finish != SC_PHONE3D_FINISH_PLAIN) {
        // the glossy band
        float edge = y - 126.6f;
        float gloss = model->finish == SC_PHONE3D_FINISH_BAND
                    ? 39 - 13 * x / 76.81f
                    : 4 + 5 * x / 76.81f;
        gloss -= 9 * smooth(140, 160, y);
        float blue = model->finish == SC_PHONE3D_FINISH_BAND ? 6 : 0;
        float t = smooth(-0.05f, 0.05f, edge);
        add_light(&color, gloss, gloss, gloss + blue, t);
        color = scale(color, 1 - 0.06f * bump(edge, 0.12f));
    }
    float luminance = (color.r + color.g + color.b) / 3;
    struct swelling swelling = {
        luminance > 128 ? 20 : 46, 34, 0.52f, 0.50f, 2.2f, 1.0f,
    };
    return add_swelling(color, &VIVO_DISC, x, y, &swelling);
}

static void
paint_vivo(struct sc_canvas *canvas, const struct sc_phone3d_model *model) {
    sc_canvas_apply(canvas, apply_vivo, model);

    bool plain = model->finish == SC_PHONE3D_FINISH_PLAIN;
    struct rgb ink = plain ? rgb(21, 21, 23)
                   : model->finish == SC_PHONE3D_FINISH_BAND
                   ? rgb(252, 255, 247) : gray(222);
    struct sc_placement at =
        plain ? turned(7.9f, 148, 1.035f, 1.4f) : turned(9.2f, 152.2f, 1, 1);
    float width = plain ? 1.05f : 0.85f;
    sc_canvas_draw_path(canvas, VIVO_MARK, &at, width, false, ink, 1);

    // the dot of the i is a diamond
    float x = at.x - 0.35f * at.scale_y;
    float y = at.y - 6.95f * at.scale_x;
    float r = 0.42f * at.scale_y;
    sc_canvas_draw_line(canvas, x - r / 2, y - r / 2, x + r / 2, y + r / 2,
                        1.41f * r, ink, 1);

    // the flash, in three parts
    struct sc_box flash = box_around(7.35f, 10.7f, 1.42f, 4.8f);
    sc_canvas_draw_box(canvas, flash, 1.42f, 0.3f,
                       plain ? gray(60) : gray(178), 0.8f);
    sc_canvas_fill_box(canvas, flash, 1.42f, rgb(242, 240, 232), 1);
    for (int i = -1; i <= 1; ++i) {
        float cy = 10.7f + 3.1f * i;
        sc_canvas_draw_box(canvas, box_around(7.35f, cy, 1.1f, 1.35f), 0.9f,
                           0.14f, rgb(212, 208, 196), 0.9f);
        sc_canvas_add_spot(canvas, 7.35f + 0.35f * i, cy, 1.1f,
                           i ? rgb(-6, -24, -96) : rgb(-46, -46, -44));
        for (int k = 0; k < 2; ++k) {
            sc_canvas_add_arc(canvas, 7.35f, cy, 0.7f, 0.4f, 30 + 180 * k, 8,
                              gray(-22));
        }
    }
}

static struct rgb
apply_vivo_disc(struct rgb color, float x, float y, const void *userdata) {
    (void) color;
    (void) userdata;
    float dx = x - VIVO_DISC.left;
    float dy = y - VIVO_DISC.top;
    float edge = smooth(29.05f, 29.45f, hypotf(dx, dy));
    float light = 11 - 4 * edge;
    return rgb(light, light, light + 1);
}

static void
paint_vivo_disc(struct sc_canvas *canvas) {
    sc_canvas_apply(canvas, apply_vivo_disc, NULL);

    static const float circles[][2] = {
        {26.4f, 25.85f}, {50.35f, 25.85f}, {28.05f, 48.15f}, {48.65f, 48.15f},
    };
    for (int i = 0; i < 4; ++i) {
        sc_canvas_draw_circle(canvas, circles[i][0], circles[i][1], 7.5f, 0.24f,
                              gray(66), 0.65f);
        sc_canvas_draw_circle(canvas, circles[i][0], circles[i][1], 7.2f, 0.24f,
                              gray(8), 0.35f);
    }

    sc_canvas_fill_circle(canvas, 26.4f, 25.85f, 4.7f, gray(12), 1);
    sc_canvas_fill_circle(canvas, 28.05f, 48.15f, 4.5f, gray(9), 1);
    sc_canvas_fill_circle(canvas, 48.65f, 48.15f, 5.05f, gray(9), 1);

    struct sc_box prism = box_around(50.35f, 25.85f, 4.55f, 5.2f);
    sc_canvas_fill_box(canvas, prism, 2, gray(7), 1);
    sc_canvas_draw_box(canvas, prism, 2, 0.16f, gray(44), 0.8f);

    // the shield of ZEISS, its bottom being hollow
    static const struct rgb blue = {20, 40, 190};
    sc_canvas_fill_box(canvas, box(35.75f, 34.4f, 40.95f, 39.6f), 0.1f, blue, 1);
    sc_canvas_set_clip(canvas, box(35.7f, 36, 41, 39.65f), 0);
    sc_canvas_fill_circle(canvas, 38.35f, 44.2f, 5.35f, gray(18), 1);
    sc_canvas_reset_clip(canvas);
    struct sc_placement at = upright(36.15f, 35.95f, 0.185f, 0.19f);
    sc_canvas_draw_text(canvas, "ZEISS", &at, 5, 0.30f, gray(255), 1);
    at = upright(37.05f, 41.25f, 0.27f, 0.25f);
    sc_canvas_draw_text(canvas, "T*", &at, 5.6f, 0.24f, rgb(214, 52, 32), 1);

    sc_canvas_fill_circle(canvas, 38.4f, 15.05f, 0.5f, gray(2), 1);
    sc_canvas_fill_circle(canvas, 38.4f, 61, 1.15f, gray(20), 1);
    sc_canvas_add_spot(canvas, 38.4f, 61, 0.7f, rgb(26, 18, 34));
}

// ---------------------------------------------------------------------------
// OPPO Find X9 Ultra

// the wordmark, 20.4 units long and 4.2 high, its descenders going to 6
static const char OPPO_MARK[] =
    "M2.5 .5 C.6 .5 .5 1.4 .5 2.1 C.5 2.8 .6 3.7 2.5 3.7"
    "C4.4 3.7 4.5 2.8 4.5 2.1 C4.5 1.4 4.4 .5 2.5 .5 C2.4 .5 2.3 .5 2.2 .5"
    "M5.8 6 V2.1 C5.8 1.4 5.9 .5 7.8 .5 C9.7 .5 9.8 1.4 9.8 2.1"
    "C9.8 2.8 9.7 3.7 7.8 3.7 C6.6 3.7 6 3.4 5.8 2.7"
    "M11 6 V2.1 C11 1.4 11.1 .5 13 .5 C14.9 .5 15 1.4 15 2.1"
    "C15 2.8 14.9 3.7 13 3.7 C11.8 3.7 11.2 3.4 11 2.7"
    "M17.9 .5 C16 .5 15.9 1.4 15.9 2.1 C15.9 2.8 16 3.7 17.9 3.7"
    "C19.8 3.7 19.9 2.8 19.9 2.1 C19.9 1.4 19.8 .5 17.9 .5"
    "C17.8 .5 17.7 .5 17.6 .5";

static struct rgb
apply_oppo(struct rgb color, float x, float y, const void *userdata) {
    const struct sc_phone3d_model *model = userdata;
    color = get_gradient(model, x, y);

    if (model->finish != SC_PHONE3D_FINISH_LEATHER) {
        // brushed along large arcs
        float r = hypotf(x - 88, y - 152);
        float arcs = 0.45f * smooth_noise(0.55f * r, 0.02f * x)
                   + 0.60f * smooth_noise(2.3f * r, 5 + 0.03f * x)
                   + 0.45f * smooth_noise(6.1f * r, 3 + 0.05f * x);
        add_light(&color, 10, 16, 15, arcs);
        // its shade is a deep red
        static const struct swelling swelling = {26, 36, 0.40f, 0.40f, 3, 0.7f};
        struct rgb dark = add_swelling(color, &OPPO_DISC, x, y, &swelling);
        dark.r = mix(dark, color, 0.55f).r;
        return dark;
    }

    // two panels of leather in the metal
    float cx = x - 38.485f;
    float upper = get_rect_distance(cx, y - 58.45f, 35.9f, 55.75f, 6.2f, 2);
    float lower = get_rect_distance(cx, y - 138.15f, 35.9f, 22.25f, 6.2f, 2);
    float d = fminf(upper, lower);

    float leather = d > 0.1f || is_under_disc(&OPPO_DISC, x, y)
                  ? 0 : get_leather_light(x, y, 0.66f);
    struct rgb hide = add_leather(color, leather, 38);
    static const struct swelling swelling = {24, 35, 0.95f, 0.72f, 5, 0.45f};
    hide = add_swelling(hide, &OPPO_DISC, x, y, &swelling);

    // lighter at the top left, each strip rising to the leather
    float along = clamp01((x + 0.5f * y) / 158);
    struct rgb metal = mix(rgb(148, 139, 125), rgb(80, 72, 62), along);
    metal = scale(metal, 0.98f - 0.28f * smooth(0.2f, 1.9f, d));
    float brushed = 3 * smooth_noise(9 * (y > 114 && y < 116 ? y : x), 0.2f * y);
    color = mix(hide, lighten(metal, brushed), smooth(-0.04f, 0.04f, d));
    // the leather lies a little lower
    return scale(color, 1 - 0.50f * bump(d + 0.10f, 0.16f));
}

static void
paint_oppo(struct sc_canvas *canvas, const struct sc_phone3d_model *model) {
    sc_canvas_apply(canvas, apply_oppo, model);

    if (model->finish != SC_PHONE3D_FINISH_LEATHER) {
        struct sc_placement at = upright(28, 130.55f, 1.005f, 0.86f);
        struct sc_placement below = at;
        below.x += 0.10f;
        below.y += 0.10f;
        sc_canvas_draw_path(canvas, OPPO_MARK, &below, 0.66f, false,
                            rgb(150, 76, 48), 0.7f);
        // polished, from light to dark
        sc_canvas_draw_path(canvas, OPPO_MARK, &at, 0.62f, false,
                            rgb(196, 188, 183), 1);
        sc_canvas_set_clip(canvas, box(38.3f, 129, 50, 138), 0);
        sc_canvas_draw_path(canvas, OPPO_MARK, &at, 0.62f, false,
                            rgb(142, 130, 124), 0.7f);
        sc_canvas_reset_clip(canvas);
        return;
    }

    struct sc_placement at = turned(7.45f, 148.4f, 1, 0.86f);
    sc_canvas_draw_path(canvas, OPPO_MARK, &at, 0.62f, false, rgb(104, 97, 94),
                        1);
    struct sc_placement name = turned(8.5f, 105.9f, 0.52f, 0.40f);
    name.slant = 0.20f;
    sc_canvas_draw_text(canvas, "HASSELBLAD", &name, 7.1f, 0.62f,
                        rgb(134, 127, 124), 1);
}

// the glass is not exactly round: it has six slight corners
static float
get_oppo_radius(float angle) {
    return 28.93f - 0.43f * cosf(6 * angle);
}

float
sc_phone3d_backs_get_disc_radius(const struct sc_phone3d_model *model,
                                float angle) {
    const struct sc_phone3d_disc *disc = sc_phone3d_backs_get_disc(model);
    assert(disc);
    return disc == &OPPO_DISC ? get_oppo_radius(angle) : disc->radius;
}

static struct rgb
apply_oppo_disc(struct rgb color, float x, float y, const void *userdata) {
    (void) color;
    (void) userdata;
    float dx = x - OPPO_DISC.left;
    float dy = y - OPPO_DISC.top;
    float edge = hypotf(dx, dy) - get_oppo_radius(atan2f(dy, dx));
    float light = 11 - 5 * smooth(-0.6f, 0, edge);
    return rgb(light, light + 2, light + 4);
}

static void
paint_oppo_disc(struct sc_canvas *canvas,
                const struct sc_phone3d_model *model) {
    sc_canvas_apply(canvas, apply_oppo_disc, NULL);
    struct rgb line = gray(52);

    paint_lens_seat(canvas, 38.5f, 19.7f, 7.15f, 5.7f);

    // The folded telephoto assemblies sit in separate tall frames.
    struct sc_box left = box_around(19.25f, 39.3f, 6.2f, 8.3f);
    sc_canvas_fill_box(canvas, left, 4.6f, gray(8), 0.7f);
    sc_canvas_draw_box(canvas, left, 4.6f, 0.22f, line, 0.85f);
    struct sc_box barrel = box_around(19.25f, 40.4f, 4.15f, 4.95f);
    sc_canvas_fill_box(canvas, barrel, 1.6f, gray(5), 1);
    sc_canvas_draw_box(canvas, barrel, 1.6f, 0.2f, gray(40), 0.9f);

    struct sc_box right = box_around(57.6f, 39.3f, 6.3f, 8.35f);
    sc_canvas_fill_box(canvas, right, 4.6f, gray(8), 0.7f);
    sc_canvas_draw_box(canvas, right, 4.6f, 0.22f, line, 0.85f);
    barrel = box_around(57.6f, 38.1f, 3.6f, 4);
    sc_canvas_fill_box(canvas, barrel, 1.4f, gray(4), 1);
    sc_canvas_draw_box(canvas, barrel, 1.4f, 0.16f, gray(30), 0.9f);

    paint_lens_seat(canvas, 38.4f, 59, 7.15f, 4.2f);

    // The small color sensor, separate from the four cameras.
    sc_canvas_fill_circle(canvas, 52.1f, 53.05f, 1.45f, gray(9), 1);
    const struct sc_lens sensor = {0.95f, {40, 40, 74}, {40, 44, 60}};
    sc_canvas_draw_lens(canvas, 52.1f, 53.05f, &sensor);
    sc_canvas_fill_circle(canvas, 52.2f, 25.65f, 1, gray(168), 1);
    sc_canvas_fill_circle(canvas, 55, 24.6f, 0.8f, gray(3), 1);
    sc_canvas_fill_circle(canvas, 55, 26.6f, 0.8f, gray(3), 1);
    sc_canvas_fill_circle(canvas, 24.8f, 25.6f, 1.2f, gray(20), 0.35f);

    // the texts along the edge, read all around it
    static const struct {
        const char *text;
        float x, y; // its center
        float angle;
    } texts[] = {
        {"F 1.5-3.5", 20.3f, 22, -45},
        {"LUMO", 56, 21.3f, 42},
        {"14-230mm", 20.5f, 57, -140},
        {"Camera System", 57.7f, 56.5f, 139},
    };
    for (int i = 0; i < 4; ++i) {
        int count = 0;
        while (texts[i].text[count]) {
            ++count;
        }
        const float advance = 6;
        const float unit = 0.135f;
        float half = (count * advance - 2) * unit / 2;
        float a = texts[i].angle * 3.14159265f / 180;
        struct sc_placement at = {
            .x = texts[i].x - half * cosf(a) + 3 * unit * sinf(a),
            .y = texts[i].y - half * sinf(a) - 3 * unit * cosf(a),
            .scale_x = unit,
            .scale_y = unit,
            .angle = texts[i].angle,
        };
        sc_canvas_draw_text(canvas, texts[i].text, &at, advance, 0.13f,
                            gray(98), 0.75f);
    }

    if (model->finish != SC_PHONE3D_FINISH_LEATHER) {
        // the mark of Hasselblad
        for (int side = 0; side < 2; ++side) {
            float x = 38.1f + 3.1f * side;
            sc_canvas_draw_line(canvas, x, 36.35f, x - 1.55f, 42.5f, 1.45f,
                                gray(116), 1);
        }
        sc_canvas_draw_line(canvas, 34.4f, 39.6f, 40.5f, 39.3f, 0.95f,
                            gray(116), 1);
        sc_canvas_shade_box(canvas, box(34, 41.4f, 43, 43.5f), 0, 2.4f, 0.6f);
    }
}

bool
sc_phone3d_backs_is_detailed(const struct sc_phone3d_model *model) {
    return model->style == SC_PHONE3D_STYLE_NOTHING
        || sc_phone3d_backs_get_disc(model);
}

void
sc_phone3d_backs_paint(struct sc_canvas *canvas,
                       const struct sc_phone3d_model *model) {
    switch (model->style) {
        case SC_PHONE3D_STYLE_NOTHING:
            paint_nothing(canvas, model);
            break;
        case SC_PHONE3D_STYLE_XIAOMI:
            paint_xiaomi(canvas, model);
            break;
        case SC_PHONE3D_STYLE_VIVO:
            paint_vivo(canvas, model);
            break;
        default:
            assert(model->style == SC_PHONE3D_STYLE_OPPO);
            paint_oppo(canvas, model);
            break;
    }
}

void
sc_phone3d_backs_paint_disc(struct sc_canvas *canvas,
                            const struct sc_phone3d_model *model) {
    if (model->style == SC_PHONE3D_STYLE_XIAOMI) {
        paint_xiaomi_disc(canvas);
    } else if (model->style == SC_PHONE3D_STYLE_VIVO) {
        paint_vivo_disc(canvas);
    } else {
        assert(model->style == SC_PHONE3D_STYLE_OPPO);
        paint_oppo_disc(canvas, model);
    }
}

float
sc_phone3d_backs_get_disc_cover(const struct sc_phone3d_model *model, float x,
                                float y) {
    const struct sc_phone3d_disc *disc = sc_phone3d_backs_get_disc(model);
    float dx = x - disc->left;
    float dy = y - disc->top;
    float radius = sc_phone3d_backs_get_disc_radius(model, atan2f(dy, dx));
    return 1 - smooth(radius - 0.10f, radius - 0.02f, hypotf(dx, dy));
}
