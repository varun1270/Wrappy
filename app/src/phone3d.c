#include "phone3d.h"

#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "phone3d_backs.h"
#include "phone3d_skin.h"
#include "util/log.h"

// The phone is a software-projected 3D model drawn with SDL_RenderGeometry().
// There is no depth buffer: the body is convex (back-face culling is enough),
// and everything protruding from it (camera plate, side buttons) is drawn either
// before or after it, depending on which side of its face the viewer is.

#define PI 3.14159265f

// The dimensions and the colors of the phones are in phone3d_model.c

// Free space around the phone in the window (for buttons, shadow and rotation)
#define MARGIN_X 12.f
#define MARGIN_Y 14.f

// how much the content may be stretched to fill the display
#define MAX_CONTENT_STRETCH 0.05f
#define CAMERA_DISTANCE 580.f
#define ROTATION_SPEED 0.008f // radians per pixel
#define SNAP_ANGLE (3.f * PI / 180)
#define FEATHER 0.9f // antialiasing border, in pixels
#define SUPERSAMPLING 2

// A skin covers the back and wraps around the frame, up to the front rim
#define SKIN_WRAP 8.f // artwork used beyond each edge of the back
#define SKIN_RINGS 12 // of the frame profile covered by the skin

#define CORNER_STEPS 20
#define OUTLINE_POINTS (4 * (CORNER_STEPS + 1))
#define CHAMFER_STEPS 6
#define RINGS (2 * (CHAMFER_STEPS + 1))
#define FRAME_RINGS 19
#define EDGE_PIECES 64 // of the straight parts of the frame
#define CAP_STEPS 6

#define IPHONE_ANTENNA 16.1f // from the top and bottom edges

#define SCREEN_COLUMNS 16
#define SCREEN_MIDDLE_ROWS 32
#define SCREEN_ROWS (2 * CORNER_STEPS + SCREEN_MIDDLE_ROWS + 1)

#define BATCH_CAPACITY (3 * 1024)
#define HULL_CAPACITY (FRAME_RINGS * OUTLINE_POINTS)

struct vec3 {
    float x, y, z;
};

#define material sc_phone3d_material

static const struct material CAMERA_TRIM = {0.21f, 0.21f, 0.23f,
                                            0.35f, 0, true};
static const struct material DARK = {0.13f, 0.13f, 0.13f, 0.04f, 30, false};
static const struct material GLASS = {0.015f, 0.015f, 0.02f, 0.06f, 60, false};
static const struct material BLACK = {0.038f, 0.036f, 0.038f, 0.05f, 60, false};
static const struct material LASER = {0.10f, 0.08f, 0.07f, 0.04f, 30, false};
static const struct material HOLE = {0.02f, 0.02f, 0.03f, 0, 1, false};

// a ring of the side of a slab, between its bottom and top faces
struct ring {
    float inset; // from the outline
    float height; // from the bottom face
    float angle; // of the normal, in degrees, from -90 (bottom) to 90 (top)
    float tint; // brightness, for the polished strips and the grooves
    float back; // how much it takes the color of the back glass, from 0 to 1
};

// The metal frames, from the back to the front. The rings 7 to 11 are always the
// flat (or almost flat) part of the sides, and the last ones the front glass.

// two narrow bevels, separated from the glasses by dark grooves
static const struct ring GALAXY_PROFILE[FRAME_RINGS] = {
    {1.50f, 0.00f, -90, 1.00f, 1},
    {1.24f, 0.05f, -84, 0.94f, 0},
    {1.04f, 0.16f, -80, 0.40f, 0},
    {0.72f, 0.38f, -74, 0.40f, 0},
    {0.56f, 0.52f, -56, 0.88f, 0},
    {0.28f, 0.82f, -46, 0.92f, 0},
    {0.12f, 1.10f, -24, 0.56f, 0},
    {0.00f, 1.45f, 0, 0.98f, 0},
    {0.00f, 2.90f, 0, 0.98f, 0},
    {0.00f, 3.95f, 0, 0.98f, 0},
    {0.00f, 5.00f, 0, 0.98f, 0},
    {0.00f, 6.45f, 0, 0.98f, 0},
    {0.16f, 6.85f, 24, 0.90f, 0},
    {0.40f, 7.18f, 44, 1.05f, 0},
    {0.80f, 7.45f, 50, 0.95f, 0},
    {0.95f, 7.56f, 56, 0.30f, 0},
    {1.10f, 7.66f, 62, 0.04f, 0},
    {1.35f, 7.84f, 76, 0.04f, 0},
    {1.60f, 7.90f, 90, 0.03f, 0},
};

// polished: bright bands with a dark line between them
static const struct ring PIXEL_PROFILE[FRAME_RINGS] = {
    {1.65f, 0.00f, -90, 1.00f, 1},
    {1.54f, 0.03f, -84, 0.20f, 0.75f},
    {1.40f, 0.08f, -80, 0.10f, 0.5f},
    {1.18f, 0.18f, -74, 0.10f, 0.45f},
    {1.04f, 0.29f, -56, 0.98f, 0},
    {0.58f, 0.68f, -42, 1.02f, 0},
    {0.42f, 0.88f, -30, 0.24f, 0},
    {0.26f, 1.15f, -20, 0.96f, 0},
    {0.00f, 2.60f, 0, 1.00f, 0},
    {0.00f, 4.30f, 0, 1.00f, 0},
    {0.00f, 6.00f, 0, 1.00f, 0},
    {0.10f, 7.10f, 8, 0.92f, 0},
    {0.36f, 7.65f, 28, 0.90f, 0},
    {0.52f, 7.86f, 40, 1.12f, 0},
    {0.84f, 8.16f, 48, 1.12f, 0},
    {0.98f, 8.27f, 58, 0.36f, 0},
    {1.24f, 8.42f, 72, 0.20f, 0},
    {1.60f, 8.55f, 82, 0.04f, 0},
    {1.95f, 8.60f, 90, 0.03f, 0},
};

// one block of satin metal, rounded all the way to its back
static const struct ring IPHONE_PROFILE[FRAME_RINGS] = {
    {3.79f, 0.00f, -90, 1.00f, 1},
    {2.60f, 0.02f, -83, 1.00f, 0.1f},
    {1.95f, 0.07f, -77, 1.00f, 0},
    {1.48f, 0.18f, -69, 1.00f, 0},
    {1.10f, 0.33f, -59, 1.00f, 0},
    {0.78f, 0.56f, -49, 1.00f, 0},
    {0.44f, 0.96f, -36, 1.00f, 0},
    {0.08f, 2.00f, -11, 1.00f, 0},
    {0.00f, 3.40f, 0, 1.00f, 0},
    {0.00f, 4.38f, 0, 1.00f, 0},
    {0.00f, 5.20f, 0, 1.00f, 0},
    {0.02f, 6.20f, 3, 1.00f, 0},
    {0.15f, 7.37f, 12, 1.00f, 0},
    {0.45f, 8.02f, 30, 1.00f, 0},
    {0.90f, 8.62f, 60, 1.00f, 0},
    {1.14f, 8.66f, 80, 0.70f, 0},
    {1.24f, 8.67f, 82, 0.04f, 0},
    {2.10f, 8.72f, 86, 0.03f, 0},
    {2.61f, 8.75f, 90, 0.03f, 0},
};

// flat sides between two even bevels, the clear glass reaching the first one
static const struct ring NOTHING_PROFILE[FRAME_RINGS] = {
    {1.45f, 0.00f, -90, 1.00f, 1},
    {1.33f, 0.02f, -84, 0.84f, 0.50f},
    {1.20f, 0.08f, -74, 1.00f, 0},
    {0.95f, 0.22f, -62, 1.04f, 0},
    {0.68f, 0.42f, -52, 1.04f, 0},
    {0.42f, 0.68f, -40, 1.00f, 0},
    {0.18f, 1.05f, -24, 0.98f, 0},
    {0.00f, 1.60f, 0, 0.98f, 0},
    {0.00f, 3.00f, 0, 0.98f, 0},
    {0.00f, 4.50f, 0, 0.98f, 0},
    {0.00f, 6.00f, 0, 0.98f, 0},
    {0.00f, 7.40f, 0, 0.98f, 0},
    {0.16f, 7.90f, 22, 0.96f, 0},
    {0.45f, 8.28f, 42, 1.02f, 0},
    {0.80f, 8.52f, 52, 0.98f, 0},
    {0.97f, 8.60f, 60, 0.30f, 0},
    {1.20f, 8.72f, 70, 0.04f, 0},
    {1.45f, 8.90f, 80, 0.04f, 0},
    {1.70f, 8.99f, 90, 0.03f, 0},
};

// wide and slightly rounded edges, polished next to the back
static const struct ring XIAOMI_PROFILE[FRAME_RINGS] = {
    {1.80f, 0.00f, -90, 1.00f, 1},
    {1.74f, 0.02f, -84, 0.82f, 0.60f},
    {1.66f, 0.06f, -80, 1.02f, 0},
    {1.35f, 0.16f, -68, 1.02f, 0},
    {0.95f, 0.34f, -56, 1.00f, 0},
    {0.55f, 0.62f, -42, 0.98f, 0},
    {0.20f, 1.10f, -24, 0.98f, 0},
    {0.02f, 1.80f, -4, 0.98f, 0},
    {0.00f, 3.10f, 0, 0.98f, 0},
    {0.00f, 4.70f, 0, 0.98f, 0},
    {0.00f, 6.20f, 0, 0.98f, 0},
    {0.02f, 7.55f, 4, 0.98f, 0},
    {0.18f, 8.20f, 22, 0.96f, 0},
    {0.48f, 8.62f, 42, 1.00f, 0},
    {0.82f, 8.86f, 54, 0.96f, 0},
    {0.97f, 8.94f, 60, 0.30f, 0},
    {1.20f, 9.07f, 70, 0.04f, 0},
    {1.45f, 9.25f, 80, 0.04f, 0},
    {1.70f, 9.35f, 90, 0.03f, 0},
};

// flat sides, with a bright rim around the back
static const struct ring VIVO_PROFILE[FRAME_RINGS] = {
    {1.56f, 0.00f, -90, 1.00f, 1},
    {1.48f, 0.02f, -84, 0.55f, 0.60f},
    {1.38f, 0.06f, -78, 0.86f, 0},
    {1.18f, 0.14f, -70, 1.08f, 0},
    {0.82f, 0.32f, -56, 1.04f, 0},
    {0.46f, 0.60f, -42, 1.00f, 0},
    {0.18f, 1.00f, -25, 0.98f, 0},
    {0.00f, 1.55f, 0, 0.98f, 0},
    {0.00f, 2.90f, 0, 0.98f, 0},
    {0.00f, 4.25f, 0, 0.98f, 0},
    {0.00f, 5.60f, 0, 0.98f, 0},
    {0.00f, 6.95f, 0, 0.98f, 0},
    {0.16f, 7.42f, 22, 0.96f, 0},
    {0.42f, 7.78f, 42, 1.02f, 0},
    {0.74f, 8.02f, 52, 0.98f, 0},
    {0.90f, 8.10f, 60, 0.30f, 0},
    {1.12f, 8.22f, 70, 0.04f, 0},
    {1.38f, 8.40f, 80, 0.04f, 0},
    {1.62f, 8.49f, 90, 0.03f, 0},
};

// a narrow bevel and a groove around the back
static const struct ring OPPO_PROFILE[FRAME_RINGS] = {
    {0.90f, 0.00f, -90, 1.00f, 1},
    {0.82f, 0.03f, -82, 0.50f, 0.50f},
    {0.70f, 0.10f, -74, 0.52f, 0},
    {0.56f, 0.20f, -62, 0.80f, 0},
    {0.38f, 0.36f, -50, 1.02f, 0},
    {0.22f, 0.56f, -38, 1.04f, 0},
    {0.08f, 0.86f, -22, 1.00f, 0},
    {0.00f, 1.30f, 0, 0.98f, 0},
    {0.00f, 2.80f, 0, 0.98f, 0},
    {0.00f, 4.30f, 0, 0.98f, 0},
    {0.00f, 5.80f, 0, 0.98f, 0},
    {0.00f, 7.10f, 0, 0.98f, 0},
    {0.16f, 7.56f, 22, 0.96f, 0},
    {0.42f, 7.92f, 42, 1.04f, 0},
    {0.74f, 8.16f, 52, 0.98f, 0},
    {0.90f, 8.25f, 60, 0.30f, 0},
    {1.12f, 8.37f, 70, 0.04f, 0},
    {1.38f, 8.55f, 80, 0.04f, 0},
    {1.62f, 8.65f, 90, 0.03f, 0},
};

// an extruded rounded rectangle with rounded edges
struct slab {
    // the side profile (FRAME_RINGS rings), or NULL for plain rounded edges
    const struct ring *profile;
    struct vec3 origin; // center of the bottom face
    struct vec3 ax, ay, az; // az is the extrusion direction
    float hw, hh, radius, depth, chamfer;
    float power; // of the corners, 0 for circular ones
    const struct material *top;
    const struct material *bottom;
    const struct material *side;
};

struct camera {
    float m[3][3]; // model to world
    struct vec3 eye; // world coordinates
    float center_x, center_y, focal;
    // how strong and where the reflections are, depending on the angles
    float shine; // from 0 (straight on) to 1
    float sweep; // from -1 to 1
    SDL_Texture *skin; // NULL for the bare phone
    const struct sc_phone3d_model *model;
    float flash_light; // how much the flash is lit, from 0 to 1
};

struct point {
    float x, y;
    SDL_FColor color;
};

struct batch {
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    int count;
    SDL_Vertex vertices[BATCH_CAPACITY];
    // untextured triangles to be drawn over the textured ones, gathered to not
    // switch the texture for each of them
    int overlay_count;
    SDL_Vertex overlay[BATCH_CAPACITY];
};

static inline struct vec3
vec3(float x, float y, float z) {
    struct vec3 v = {x, y, z};
    return v;
}

static inline struct vec3
add(struct vec3 a, struct vec3 b) {
    return vec3(a.x + b.x, a.y + b.y, a.z + b.z);
}

static inline struct vec3
sub(struct vec3 a, struct vec3 b) {
    return vec3(a.x - b.x, a.y - b.y, a.z - b.z);
}

static inline struct vec3
mul(struct vec3 a, float f) {
    return vec3(a.x * f, a.y * f, a.z * f);
}

static inline float
dot(struct vec3 a, struct vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static inline struct vec3
cross(struct vec3 a, struct vec3 b) {
    return vec3(a.y * b.z - a.z * b.y,
                a.z * b.x - a.x * b.z,
                a.x * b.y - a.y * b.x);
}

static inline struct vec3
normalize(struct vec3 a) {
    float len = sqrtf(dot(a, a));
    return len > 0 ? mul(a, 1 / len) : a;
}

static const struct ring *
get_frame_profile(const struct sc_phone3d_model *model) {
    switch (model->style) {
        case SC_PHONE3D_STYLE_GALAXY:
            return GALAXY_PROFILE;
        case SC_PHONE3D_STYLE_PIXEL:
            return PIXEL_PROFILE;
        case SC_PHONE3D_STYLE_NOTHING:
            return NOTHING_PROFILE;
        case SC_PHONE3D_STYLE_XIAOMI:
            return XIAOMI_PROFILE;
        case SC_PHONE3D_STYLE_VIVO:
            return VIVO_PROFILE;
        case SC_PHONE3D_STYLE_OPPO:
            return OPPO_PROFILE;
        default:
            assert(model->style == SC_PHONE3D_STYLE_IPHONE);
            return IPHONE_PROFILE;
    }
}

// Some colors of a phone are a little thicker than the others: the factor to
// apply to the heights of its profile
static inline float
get_profile_scale(const struct ring *profile, float depth) {
    return depth / profile[FRAME_RINGS - 1].height;
}

// some rotated views are larger than the front view: the factor to apply to
// make the phone fit in the window
static float
get_fit_factor(const struct sc_phone3d *phone, const float m[3][3]) {
    // the box enclosing the body and what protrudes from it
    float hw = phone->model->half_width + 1;
    float hh = phone->model->half_height;
    float hd = phone->painted.depth / 2 + phone->painted.protrusion;

    float max_x = 0;
    float max_y = 0;
    for (int i = 0; i < 8; ++i) {
        float x = i & 1 ? hw : -hw;
        float y = i & 2 ? hh : -hh;
        float z = i & 4 ? hd : -hd;
        float wx = m[0][0] * x + m[0][1] * y + m[0][2] * z;
        float wy = m[1][0] * x + m[1][1] * y + m[1][2] * z;
        float wz = m[2][0] * x + m[2][1] * y + m[2][2] * z;
        float s = phone->focal / (CAMERA_DISTANCE - wz);
        max_x = fmaxf(max_x, fabsf(s * wx));
        max_y = fmaxf(max_y, fabsf(s * wy));
    }

    // the center is at the middle of the window
    float factor = 1;
    if (max_x > 0) {
        factor = fminf(factor, 0.98f * (phone->center_x - phone->render_margin) / max_x);
    }
    if (max_y > 0) {
        factor = fminf(factor, 0.98f * (phone->center_y - phone->render_margin) / max_y);
    }
    return factor;
}

static struct camera
get_camera(const struct sc_phone3d *phone) {
    float cy = cosf(phone->yaw);
    float sy = sinf(phone->yaw);
    float cp = cosf(phone->pitch);
    float sp = sinf(phone->pitch);
    // in landscape, the phone is turned with its top to the left
    float cr = cosf(phone->roll);
    float sr = sinf(phone->roll);
    if (phone->landscape) {
        float previous = cr;
        cr = sr;
        sr = -previous;
    }

    // Rx(pitch) * Ry(yaw)
    float a[3][3] = {
        {cy, 0, sy},
        {-sp * sy, cp, sp * cy},
        {-cp * sy, -sp, cp * cy},
    };
    if (phone->local_pitch) { // Ry(yaw) * Rx(pitch), for live phone motion
        a[0][1] = -sy * sp;
        a[0][2] = sy * cp;
        a[1][0] = 0;
        a[1][2] = sp;
        a[2][0] = -sy;
        a[2][1] = -cy * sp;
    }

    struct camera camera;
    for (int i = 0; i < 3; ++i) {
        // multiply by Rz(roll)
        camera.m[i][0] = a[i][0] * cr + a[i][1] * sr;
        camera.m[i][1] = -a[i][0] * sr + a[i][1] * cr;
        camera.m[i][2] = a[i][2];
    }

    // no extra shine on the straight views, the most in between
    float turn = sinf(2 * phone->yaw);
    float tip = sinf(2 * phone->pitch);
    camera.shine = fminf(1, 1.5f * fmaxf(fabsf(turn), fabsf(tip)));
    camera.sweep = 0.5f * (turn + tip);

    camera.eye = vec3(0, 0, CAMERA_DISTANCE);
    camera.skin = phone->skin_texture;
    camera.model = &phone->painted;
    camera.flash_light = phone->flash_light;
    camera.center_x = phone->center_x;
    camera.center_y = phone->center_y;
    camera.focal = phone->focal
                 * get_fit_factor(phone, (const float (*)[3]) camera.m);
    return camera;
}

static inline struct vec3
to_world(const struct camera *c, struct vec3 v) {
    return vec3(c->m[0][0] * v.x + c->m[0][1] * v.y + c->m[0][2] * v.z,
                c->m[1][0] * v.x + c->m[1][1] * v.y + c->m[1][2] * v.z,
                c->m[2][0] * v.x + c->m[2][1] * v.y + c->m[2][2] * v.z);
}

static inline struct vec3
to_model(const struct camera *c, struct vec3 v) {
    // the inverse of a rotation matrix is its transpose
    return vec3(c->m[0][0] * v.x + c->m[1][0] * v.y + c->m[2][0] * v.z,
                c->m[0][1] * v.x + c->m[1][1] * v.y + c->m[2][1] * v.z,
                c->m[0][2] * v.x + c->m[1][2] * v.y + c->m[2][2] * v.z);
}

// project a model point to renderer pixels
static inline SDL_FPoint
project(const struct camera *c, struct vec3 model) {
    struct vec3 p = to_world(c, model);
    float s = c->focal / (CAMERA_DISTANCE - p.z);
    SDL_FPoint result = {c->center_x + s * p.x, c->center_y + s * p.y};
    return result;
}

// is the face going through the model point, with this outward normal, seen?
static inline bool
is_facing(const struct camera *c, struct vec3 point, struct vec3 normal) {
    return dot(to_world(c, normal), sub(c->eye, to_world(c, point))) > 0;
}

static inline float
bump(float d, float width) {
    return expf(-(d / width) * (d / width));
}

static inline float
smoothstep(float from, float to, float v) {
    float t = fminf(1, fmaxf(0, (v - from) / (to - from)));
    return t * t * (3 - 2 * t);
}

// How a satin metal reflects the studio around it, from its normal seen by the
// viewer: a large light at the top left, reflected by the edges turned to it,
// and a narrow one on the right, beyond a dark area. The faces turned to the
// viewer keep their color.
static void
get_metal_light(const struct material *mat, struct vec3 n, float *diffuse,
                float *white) {
    float tilt = hypotf(n.x, n.y);
    float right = tilt > 0 ? n.x / tilt : 0;
    float down = tilt > 0 ? n.y / tilt : 0;

    float opposite = smoothstep(-0.2f, 0.9f, right);
    float light = (1 - opposite) * (1 - (down > 0 ? 0.55f : 0.35f) * down)
                * bump(tilt - 0.51f, 0.26f);
    float narrow_light = opposite * bump(tilt - 0.65f,
                                         tilt < 0.65f ? 0.09f : 0.14f);
    float dark = fmaxf(opposite, 0.4f * down) * smoothstep(0, 0.08f, tilt)
               * bump(tilt - 0.34f, 0.26f);

    float strength = mat->specular;
    float luminance = (mat->r + mat->g + mat->b) / 3;
    *diffuse = 1 + strength * (0.8f * light + 0.25f * narrow_light)
                 - 0.6f * dark - 0.2f * smoothstep(0.75f, 1, tilt);
    *white = strength * (0.45f * luminance * light + 0.36f * narrow_light);
}

static SDL_FColor
shade(const struct camera *c, const struct material *mat, struct vec3 point,
      struct vec3 normal, float tint) {
    // the light is attached to the viewer, so highlights move on rotation
    struct vec3 n = normalize(to_world(c, normal));

    if (mat->metal) {
        float diffuse;
        float white;
        get_metal_light(mat, n, &diffuse, &white);

        // the metal is lighter at the top than at the bottom
        float along = point.y / c->model->half_height;
        diffuse *= tint * (1 - SC_PHONE3D_METAL_FALLOFF * along);
        white *= fminf(1, tint);

        // reflections of the lights sliding along the metal on rotation
        float shift = 0.6f * n.y + 0.4f * n.x + 0.6f * c->sweep;
        white += c->shine * mat->specular
               * (0.10f * bump(along + 0.45f - shift, 0.38f)
                  + 0.07f * bump(along - 0.55f - shift, 0.30f));

        SDL_FColor color = {
            sc_phone3d_model_light(mat->r, diffuse, white),
            sc_phone3d_model_light(mat->g, diffuse, white),
            sc_phone3d_model_light(mat->b, diffuse, white),
            1,
        };
        return color;
    }

    struct vec3 light = normalize(vec3(-0.45f, -0.55f, 0.70f));
    struct vec3 view = normalize(sub(c->eye, to_world(c, point)));
    struct vec3 half = normalize(add(light, view));
    float diffuse = 0.45f + 0.65f * fmaxf(0, dot(n, light));
    float specular = mat->specular
                   * powf(fmaxf(0, dot(n, half)), mat->shininess);

    SDL_FColor color = {
        fminf(1, tint * (mat->r * diffuse + specular)),
        fminf(1, tint * (mat->g * diffuse + specular)),
        fminf(1, tint * (mat->b * diffuse + specular)),
        1,
    };
    return color;
}

static void
batch_flush(struct batch *batch) {
    if (batch->count) {
        bool ok = SDL_RenderGeometry(batch->renderer, batch->texture,
                                     batch->vertices, batch->count, NULL, 0);
        if (!ok) {
            LOGE("Could not render geometry: %s", SDL_GetError());
        }
        batch->count = 0;
    }
}

// Draw the pending triangles, then the overlay over them
//
// To be called once a convex surface is complete (its visible triangles do not
// overlap, so the order between them does not matter)
static void
batch_flush_overlay(struct batch *batch) {
    batch_flush(batch);
    if (batch->overlay_count) {
        bool ok = SDL_RenderGeometry(batch->renderer, NULL, batch->overlay,
                                     batch->overlay_count, NULL, 0);
        if (!ok) {
            LOGE("Could not render geometry: %s", SDL_GetError());
        }
        batch->overlay_count = 0;
    }
}

static void
batch_overlay_triangle(struct batch *batch, SDL_Vertex a, SDL_Vertex b,
                       SDL_Vertex c) {
    if (batch->overlay_count + 3 > BATCH_CAPACITY) {
        batch_flush_overlay(batch);
    }
    batch->overlay[batch->overlay_count++] = a;
    batch->overlay[batch->overlay_count++] = b;
    batch->overlay[batch->overlay_count++] = c;
}

static void
batch_set_texture(struct batch *batch, SDL_Texture *texture) {
    if (batch->texture != texture) {
        batch_flush(batch);
        batch->texture = texture;
    }
}

static void
batch_triangle(struct batch *batch, SDL_Vertex a, SDL_Vertex b, SDL_Vertex c) {
    if (batch->count + 3 > BATCH_CAPACITY) {
        batch_flush(batch);
    }
    batch->vertices[batch->count++] = a;
    batch->vertices[batch->count++] = b;
    batch->vertices[batch->count++] = c;
}

static void
batch_quad(struct batch *batch, SDL_Vertex a, SDL_Vertex b, SDL_Vertex c,
           SDL_Vertex d) {
    batch_triangle(batch, a, b, c);
    batch_triangle(batch, a, c, d);
}

static inline SDL_Vertex
vertex(float x, float y, SDL_FColor color) {
    SDL_Vertex v = {{x, y}, color, {0, 0}};
    return v;
}

// point i of the outline of a rounded rectangle centered on (0, 0), reduced by
// inset, along with the outward normal
//
// The corners are quarters of a superellipse of exponent power (0 and 2 for a
// circle), its extent being the radius.
static void
get_outline_point(float hw, float hh, float radius, float power, float inset,
                  int i, float *x, float *y, float *nx, float *ny) {
    static const float sx[] = {1, -1, -1, 1};
    static const float sy[] = {1, 1, -1, -1};

    int corner = i / (CORNER_STEPS + 1);
    int step = i % (CORNER_STEPS + 1);
    float angle = PI / 2 * (corner + (float) step / CORNER_STEPS);

    *nx = cosf(angle);
    *ny = sinf(angle);
    float px = *nx;
    float py = *ny;
    if (power && power != 2) {
        float ax = fabsf(*nx);
        float ay = fabsf(*ny);
        float scale = powf(powf(ax, power) + powf(ay, power), -1 / power);
        ax *= scale;
        ay *= scale;
        px = sx[corner] * ax;
        py = sy[corner] * ay;
        // the gradient of |x|^power + |y|^power
        float gx = powf(ax, power - 1);
        float gy = powf(ay, power - 1);
        float length = hypotf(gx, gy);
        *nx = sx[corner] * gx / length;
        *ny = sy[corner] * gy / length;
    }
    *x = sx[corner] * (hw - radius) + radius * px - inset * *nx;
    *y = sy[corner] * (hh - radius) + radius * py - inset * *ny;
}

static struct vec3
slab_point(const struct slab *slab, float u, float v, float n) {
    return add(slab->origin, add(mul(slab->ax, u),
                                 add(mul(slab->ay, v), mul(slab->az, n))));
}

static struct vec3
slab_direction(const struct slab *slab, float u, float v, float n) {
    return add(mul(slab->ax, u),
               add(mul(slab->ay, v), mul(slab->az, n)));
}

struct mesh_vertex {
    struct vec3 position;
    struct vec3 normal;
    const struct material *material;
    float tint;
    float back;
    bool skinned;
    // position on the unwrapped skin, in model coordinates of the back
    float skin_x, skin_y;
};

static inline int
get_ring_count(const struct slab *slab) {
    return slab->profile ? FRAME_RINGS : RINGS;
}

static void
get_ring_vertex(const struct slab *slab, int ring, int i,
                struct mesh_vertex *out) {
    float angle;
    float inset;
    float n;
    float tint = 1;
    float back = 0;
    if (slab->profile) {
        const struct ring *r = &slab->profile[ring];
        angle = r->angle * PI / 180;
        inset = r->inset;
        n = r->height * get_profile_scale(slab->profile, slab->depth);
        tint = r->tint;
        back = r->back;
    } else {
        bool top = ring > CHAMFER_STEPS;
        int step = top ? ring - CHAMFER_STEPS - 1 : ring;
        angle = PI / 2 * step / CHAMFER_STEPS - (top ? 0 : PI / 2);

        float c = slab->chamfer;
        inset = c * (1 - cosf(angle));
        n = top ? slab->depth - c * (1 - sinf(angle))
                : c * (1 + sinf(angle));
    }

    float x, y, nx, ny;
    get_outline_point(slab->hw, slab->hh, slab->radius, slab->power, inset, i,
                      &x, &y, &nx, &ny);

    out->position = slab_point(slab, x, y, n);
    out->normal = slab_direction(slab, nx * cosf(angle), ny * cosf(angle),
                                 sinf(angle));
    out->material = slab->side;
    out->tint = tint;
    out->back = back;

    // the skin goes on beyond the back by the distance along the profile
    out->skinned = false;
    out->skin_x = 0;
    out->skin_y = 0;
    if (slab->profile) {
        float length = 0;
        for (int k = 1; k <= ring && k < SKIN_RINGS; ++k) {
            const struct ring *a = &slab->profile[k - 1];
            const struct ring *b = &slab->profile[k];
            length += hypotf(b->inset - a->inset, b->height - a->height);
        }
        get_outline_point(slab->hw, slab->hh, slab->radius, slab->power,
                          slab->chamfer, i, &x, &y, &nx, &ny);
        out->skin_x = x + nx * length;
        out->skin_y = y + ny * length;
    }
}

// vertex of the flat top or bottom face, at t (0: center, 1: outline)
static void
get_cap_vertex(const struct slab *slab, bool top, float t, int i,
               struct mesh_vertex *out) {
    // the edges of the profile may be different
    float inset = slab->profile && top ? slab->profile[FRAME_RINGS - 1].inset
                                       : slab->chamfer;
    float x, y, nx, ny;
    get_outline_point(slab->hw, slab->hh, slab->radius, slab->power, inset, i,
                      &x, &y, &nx, &ny);

    out->position = slab_point(slab, x * t, y * t, top ? slab->depth : 0);
    out->normal = slab_direction(slab, 0, 0, top ? 1 : -1);
    out->material = top ? slab->top : slab->bottom;
    out->tint = 1;
    out->back = 0;
    out->skinned = false;
    out->skin_x = 0;
    out->skin_y = 0;
}

// texture coordinates of the point (x, y) of the unwrapped skin, the image
// covering the whole wrapped area with its proportions kept
static SDL_FPoint
skin_coord(const struct camera *camera, float x, float y) {
    float w = camera->skin->w;
    float h = camera->skin->h;
    float area_w = 2 * (camera->model->half_width + SKIN_WRAP);
    float area_h = 2 * (camera->model->half_height + SKIN_WRAP);
    float scale = fminf(w / area_w, h / area_h); // pixels per millimeter
    // seen from the back, x is mirrored
    SDL_FPoint p = {0.5f - x * scale / w, 0.5f + y * scale / h};
    return p;
}

// brightness of the laminated surface facing this direction
static SDL_FColor
get_skin_light(const struct camera *camera, struct vec3 normal) {
    struct vec3 light = normalize(vec3(-0.45f, -0.55f, 0.70f));
    struct vec3 n = normalize(to_world(camera, normal));
    float lit = fminf(1, 0.70f + 0.43f * fmaxf(0, dot(n, light)));
    SDL_FColor color = {lit, lit, lit, 1};
    return color;
}

// the gloss of the laminate over the skin: highlights following the curves, and
// shading where the surface turns away
static SDL_FColor
get_skin_gloss(const struct camera *camera, struct vec3 point,
               struct vec3 normal) {
    struct vec3 n = normalize(to_world(camera, normal));
    struct vec3 view = normalize(sub(camera->eye, to_world(camera, point)));
    struct vec3 light = normalize(vec3(-0.45f, -0.55f, 0.70f));
    struct vec3 rim = normalize(vec3(0.85f, -0.20f, 0.25f));
    struct vec3 half = normalize(add(light, view));
    struct vec3 rim_half = normalize(add(rim, view));

    struct vec3 m = normalize(normal);
    float curved = 1 - fabsf(m.z); // on the sides and edges
    float highlight = curved
                    * (0.20f * powf(fmaxf(0, dot(n, half)), 26)
                       + 0.20f * powf(fmaxf(0, dot(n, rim_half)), 14));
    float along = point.y / camera->model->half_height;
    float glint = (along + 0.45f - 0.6f * camera->sweep) / 0.38f;
    highlight += curved * 0.07f * camera->shine * expf(-glint * glint);

    float grazing = 1 - fmaxf(0, dot(n, view));
    float shadow = 0.45f * grazing * grazing * grazing;

    SDL_FColor color;
    if (highlight > shadow) {
        color.r = 0.90f;
        color.g = 0.87f;
        color.b = 1;
        color.a = highlight - shadow;
    } else {
        color.r = color.g = color.b = 0;
        color.a = shadow - highlight;
    }
    return color;
}

static SDL_FColor
shade_vertex(const struct camera *camera, const struct mesh_vertex *v) {
    SDL_FColor color = shade(camera, v->material, v->position, v->normal,
                             v->tint);
    const struct sc_phone3d_model *model = camera->model;
    // the metal of the backs in leather goes up to their edges
    if (v->back > 0 && model->finish != SC_PHONE3D_FINISH_LEATHER) {
        // the edge next to the back glass continues its color
        float u = (model->half_width - v->position.x) / (2 * model->half_width);
        float t = (v->position.y + model->half_height)
                / (2 * model->half_height);
        SDL_FColor glass = sc_phone3d_skin_get_back_color(model, u, t);
        struct vec3 light = normalize(vec3(-0.45f, -0.55f, 0.70f));
        struct vec3 n = normalize(to_world(camera, v->normal));
        float lit = 0.70f + 0.43f * fmaxf(0, dot(n, light));
        color.r += v->back * (glass.r * lit - color.r);
        color.g += v->back * (glass.g * lit - color.g);
        color.b += v->back * (glass.b * lit - color.b);
    }
    return color;
}

static void
draw_triangle(struct batch *batch, const struct camera *camera,
              const struct mesh_vertex *a, const struct mesh_vertex *b,
              const struct mesh_vertex *c) {
    struct vec3 normal = cross(sub(b->position, a->position),
                               sub(c->position, a->position));
    struct vec3 hint = add(a->normal, add(b->normal, c->normal));
    if (dot(normal, hint) < 0) {
        normal = mul(normal, -1);
    }
    if (!is_facing(camera, a->position, normal)) {
        return;
    }

    bool skinned = camera->skin && a->skinned && b->skinned && c->skinned;
    const struct mesh_vertex *in[] = {a, b, c};
    SDL_Vertex out[3];
    for (int i = 0; i < 3; ++i) {
        SDL_FPoint p = project(camera, in[i]->position);
        SDL_FColor color = skinned ? get_skin_light(camera, in[i]->normal)
                                   : shade_vertex(camera, in[i]);
        out[i] = vertex(p.x, p.y, color);
        if (skinned) {
            out[i].tex_coord =
                skin_coord(camera, in[i]->skin_x, in[i]->skin_y);
        }
    }
    batch_set_texture(batch, skinned ? camera->skin : NULL);
    batch_triangle(batch, out[0], out[1], out[2]);

    if (skinned) {
        for (int i = 0; i < 3; ++i) {
            out[i].color = get_skin_gloss(camera, in[i]->position,
                                          in[i]->normal);
        }
        batch_overlay_triangle(batch, out[0], out[1], out[2]);
    }
}

static void
draw_quad(struct batch *batch, const struct camera *camera,
          const struct mesh_vertex *a, const struct mesh_vertex *b,
          const struct mesh_vertex *c, const struct mesh_vertex *d) {
    draw_triangle(batch, camera, a, b, c);
    draw_triangle(batch, camera, a, c, d);
}

static int
compare_points(const void *pa, const void *pb) {
    const struct point *a = pa;
    const struct point *b = pb;
    if (a->x != b->x) {
        return a->x < b->x ? -1 : 1;
    }
    return a->y < b->y ? -1 : a->y > b->y;
}

static inline float
turn(const struct point *o, const struct point *a, const struct point *b) {
    return (a->x - o->x) * (b->y - o->y) - (a->y - o->y) * (b->x - o->x);
}

// compute the convex hull (monotone chain), return the number of points
static int
get_convex_hull(struct point *points, int count, struct point *hull) {
    qsort(points, count, sizeof(*points), compare_points);

    int k = 0;
    for (int i = 0; i < count; ++i) {
        while (k >= 2 && turn(&hull[k - 2], &hull[k - 1], &points[i]) <= 0) {
            --k;
        }
        hull[k++] = points[i];
    }
    for (int i = count - 2, lower = k + 1; i >= 0; --i) {
        while (k >= lower
                && turn(&hull[k - 2], &hull[k - 1], &points[i]) <= 0) {
            --k;
        }
        hull[k++] = points[i];
    }
    return k - 1; // the last point is the first one
}

// The bands of the frame are thinner than a pixel where it is seen edge-on: fade
// them to their mean brightness there, or their edges would look dashed
static void
soften_bands(const struct camera *camera, const struct slab *slab, int ring,
             int i, struct mesh_vertex *v) {
    int before = ring ? ring - 1 : 0;
    int after = ring + 1 < FRAME_RINGS ? ring + 1 : ring;
    struct mesh_vertex a, b;
    get_ring_vertex(slab, before, i, &a);
    get_ring_vertex(slab, after, i, &b);
    SDL_FPoint p = project(camera, a.position);
    SDL_FPoint q = project(camera, b.position);
    float width = hypotf(q.x - p.x, q.y - p.y);

    float mean = 0;
    int count = 0;
    for (int k = ring - 3; k <= ring + 3; ++k) {
        if (k >= 0 && k < FRAME_RINGS) {
            mean += slab->profile[k].tint;
            ++count;
        }
    }
    mean /= count;
    v->tint = mean + (v->tint - mean) * smoothstep(0.8f, 3, width);
}

// The silhouette of a slab on screen. Its colors are only computed if it is to be
// drawn: this is also called on each mouse move.
static int
get_slab_hull(const struct camera *camera, const struct slab *slab, bool drawn,
              struct point *hull /* HULL_CAPACITY + 1 */) {
    struct point points[HULL_CAPACITY];
    int count = 0;
    for (int ring = 0; ring < get_ring_count(slab); ++ring) {
        for (int i = 0; i < OUTLINE_POINTS; ++i) {
            struct mesh_vertex v;
            get_ring_vertex(slab, ring, i, &v);
            SDL_FPoint p = project(camera, v.position);
            points[count].x = p.x;
            points[count].y = p.y;
            if (drawn) {
                if (slab->profile) {
                    soften_bands(camera, slab, ring, i, &v);
                }
                points[count].color = shade_vertex(camera, &v);
            }
            ++count;
        }
    }
    return get_convex_hull(points, count, hull);
}

// outward offset direction for each vertex of a convex polygon
static void
get_miter(const struct point *hull, int count, int i, float *x, float *y) {
    const struct point *prev = &hull[(i + count - 1) % count];
    const struct point *cur = &hull[i];
    const struct point *next = &hull[(i + 1) % count];

    float ax = cur->y - prev->y;
    float ay = prev->x - cur->x;
    float bx = next->y - cur->y;
    float by = cur->x - next->x;
    float al = hypotf(ax, ay);
    float bl = hypotf(bx, by);
    float mx = (al > 0 ? ax / al : 0) + (bl > 0 ? bx / bl : 0);
    float my = (al > 0 ? ay / al : 0) + (bl > 0 ? by / bl : 0);
    float ml = hypotf(mx, my);
    *x = ml > 0 ? mx / ml : 0;
    *y = ml > 0 ? my / ml : 0;
}

// a border fading out around a convex polygon (antialiasing and shadow)
static void
draw_feather(struct batch *batch, const struct point *hull, int count,
             float width) {
    for (int i = 0; i < count; ++i) {
        int j = (i + 1) % count;
        float ix, iy, jx, jy;
        get_miter(hull, count, i, &ix, &iy);
        get_miter(hull, count, j, &jx, &jy);

        SDL_FColor ci = hull[i].color;
        SDL_FColor cj = hull[j].color;
        SDL_FColor ti = ci;
        SDL_FColor tj = cj;
        ti.a = 0;
        tj.a = 0;

        batch_quad(batch,
                   vertex(hull[i].x, hull[i].y, ci),
                   vertex(hull[j].x, hull[j].y, cj),
                   vertex(hull[j].x + jx * width, hull[j].y + jy * width, tj),
                   vertex(hull[i].x + ix * width, hull[i].y + iy * width, ti));
    }
}

static void
draw_shadow(struct batch *batch, const struct camera *camera,
            const struct slab *body) {
    struct point hull[HULL_CAPACITY + 1];
    int count = get_slab_hull(camera, body, true, hull);

    float unit = camera->focal / CAMERA_DISTANCE; // pixels per model unit
    SDL_FColor color = {0, 0, 0, 0.14f};
    for (int i = 0; i < count; ++i) {
        hull[i].x += 1.1f * unit;
        hull[i].y += 2.5f * unit;
        hull[i].color = color;
    }

    for (int i = 1; i + 1 < count; ++i) {
        batch_triangle(batch, vertex(hull[0].x, hull[0].y, color),
                       vertex(hull[i].x, hull[i].y, color),
                       vertex(hull[i + 1].x, hull[i + 1].y, color));
    }
    draw_feather(batch, hull, count, 5.5f * unit);
}

static struct mesh_vertex
lerp_vertex(const struct mesh_vertex *a, const struct mesh_vertex *b, float t) {
    struct mesh_vertex v = *a;
    v.position = add(a->position, mul(sub(b->position, a->position), t));
    v.normal = add(a->normal, mul(sub(b->normal, a->normal), t));
    v.skin_x += t * (b->skin_x - a->skin_x);
    v.skin_y += t * (b->skin_y - a->skin_y);
    return v;
}

static void
draw_slab(struct batch *batch, const struct camera *camera,
          const struct slab *slab) {
    struct mesh_vertex a, b, c, d;

    for (int ring = 0; ring + 1 < get_ring_count(slab); ++ring) {
        for (int i = 0; i < OUTLINE_POINTS; ++i) {
            int j = (i + 1) % OUTLINE_POINTS;
            get_ring_vertex(slab, ring, i, &a);
            get_ring_vertex(slab, ring, j, &b);
            get_ring_vertex(slab, ring + 1, j, &c);
            get_ring_vertex(slab, ring + 1, i, &d);
            if (slab->profile) {
                soften_bands(camera, slab, ring, i, &a);
                soften_bands(camera, slab, ring, j, &b);
                soften_bands(camera, slab, ring + 1, j, &c);
                soften_bands(camera, slab, ring + 1, i, &d);
            }
            bool straight = i % (CORNER_STEPS + 1) == CORNER_STEPS;
            int pieces = slab->profile && straight ? EDGE_PIECES : 1;
            for (int k = 0; k < pieces; ++k) {
                float t0 = (float) k / pieces;
                float t1 = (float) (k + 1) / pieces;
                struct mesh_vertex q[4] = {
                    lerp_vertex(&a, &b, t0), lerp_vertex(&a, &b, t1),
                    lerp_vertex(&d, &c, t1), lerp_vertex(&d, &c, t0),
                };
                for (int m = 0; m < 4; ++m) {
                    q[m].skinned = ring + 1 < SKIN_RINGS && slab->profile;
                }
                draw_quad(batch, camera, &q[0], &q[1], &q[2], &q[3]);
            }
        }
    }

    for (int top = 0; top <= 1; ++top) {
        if (!(top ? slab->top : slab->bottom)) {
            continue; // painted separately
        }
        for (int step = 0; step < CAP_STEPS; ++step) {
            float t0 = (float) step / CAP_STEPS;
            float t1 = (float) (step + 1) / CAP_STEPS;
            for (int i = 0; i < OUTLINE_POINTS; ++i) {
                int j = (i + 1) % OUTLINE_POINTS;
                get_cap_vertex(slab, top, t0, i, &a);
                get_cap_vertex(slab, top, t1, i, &b);
                get_cap_vertex(slab, top, t1, j, &c);
                get_cap_vertex(slab, top, t0, j, &d);
                draw_quad(batch, camera, &a, &b, &c, &d);
            }
        }
    }

    batch_flush_overlay(batch);
    batch_set_texture(batch, NULL);

    if (camera->skin && slab->profile) {
        return; // the edges are already smoothed by the supersampling
    }

    struct point hull[HULL_CAPACITY + 1];
    int count = get_slab_hull(camera, slab, true, hull);
    draw_feather(batch, hull, count, FEATHER);
}

// a flat rounded shape lying on a face
static void
draw_decal(struct batch *batch, const struct camera *camera,
           struct vec3 center, struct vec3 ax, struct vec3 ay,
           struct vec3 normal, float hw, float hh, float radius,
           const struct material *mat) {
    if (!is_facing(camera, center, normal)) {
        return;
    }

    struct point outline[OUTLINE_POINTS];
    for (int i = 0; i < OUTLINE_POINTS; ++i) {
        float x, y, nx, ny;
        get_outline_point(hw, hh, radius, 2, 0, i, &x, &y, &nx, &ny);
        struct vec3 p = add(center, add(mul(ax, x), mul(ay, y)));
        SDL_FPoint s = project(camera, p);
        outline[i].x = s.x;
        outline[i].y = s.y;
        outline[i].color = shade(camera, mat, p, normal, 1);
    }

    SDL_FPoint s = project(camera, center);
    SDL_Vertex middle = vertex(s.x, s.y, shade(camera, mat, center, normal, 1));
    for (int i = 0; i < OUTLINE_POINTS; ++i) {
        int j = (i + 1) % OUTLINE_POINTS;
        batch_triangle(batch, middle,
                       vertex(outline[i].x, outline[i].y, outline[i].color),
                       vertex(outline[j].x, outline[j].y, outline[j].color));
    }

    struct point hull[OUTLINE_POINTS + 1];
    int count = get_convex_hull(outline, OUTLINE_POINTS, hull);
    draw_feather(batch, hull, count, 1);
}

static struct slab
get_body(const struct sc_phone3d_model *model) {
    struct slab slab = {
        .origin = {0, 0, -model->depth / 2},
        .ax = {1, 0, 0},
        .ay = {0, 1, 0},
        .az = {0, 0, 1},
        .hw = model->half_width,
        .hh = model->half_height,
        .radius = model->radius,
        .depth = model->depth,
        .chamfer = get_frame_profile(model)[0].inset,
        .power = model->corner_power,
        .top = &GLASS,
        .bottom = NULL, // the textured back
        .side = &model->frame,
        .profile = get_frame_profile(model),
    };
    return slab;
}

// a point of the back face, from the left and top edges as seen from the back,
// raised by the given height
static struct vec3
back_point(const struct sc_phone3d_model *model, float left, float top,
           float height) {
    return vec3(model->half_width - left, top - model->half_height,
                -model->depth / 2 - height);
}

// a part protruding from the back face, its visible face painted separately
static struct slab
get_back_part(const struct sc_phone3d_model *model, float left, float top,
              float height, float hw, float hh, float radius, float depth,
              float chamfer, const struct material *side) {
    struct slab slab = {
        .origin = back_point(model, left, top, height),
        .ax = {-1, 0, 0},
        .ay = {0, 1, 0},
        .az = {0, 0, -1},
        .hw = hw,
        .hh = hh,
        .radius = radius,
        .depth = depth,
        .chamfer = chamfer,
        .top = NULL,
        .bottom = NULL,
        .side = side,
    };
    return slab;
}

// positions measured from the left and top edges, as seen from the back
#define ISLAND_LEFT 14.88f
#define ISLAND_TOP 33.2f
#define ISLAND_HALF_WIDTH 10.4f
#define ISLAND_HALF_HEIGHT 28.9f
#define ISLAND_HEIGHT 2.6f
#define ISLAND_CHAMFER 0.3f
#define LENS_RADIUS 8.47f
#define LENS_HEIGHT 1.95f
#define SIDE_LENS_LEFT 33.f
#define SIDE_LENS_RADIUS 4.78f
#define SIDE_LENS_HEIGHT 1.7f
#define FLASH_TOP 24.07f
#define FLASH_RADIUS 2.02f
static const float LENS_TOPS[] = {14.9f, 33.1f, 51.4f};

static struct slab
get_camera_island(const struct sc_phone3d_model *model) {
    return get_back_part(model, ISLAND_LEFT, ISLAND_TOP, 0, ISLAND_HALF_WIDTH,
                         ISLAND_HALF_HEIGHT, ISLAND_HALF_WIDTH, ISLAND_HEIGHT,
                         ISLAND_CHAMFER, &model->ring);
}

// the strength of the reflection moving on the back with the rotation
static float
get_sheen(const struct camera *camera) {
    float sheen = 0.17f * camera->shine;
    return sheen > 0.001f ? sheen : 0;
}

static const SDL_FColor SHEEN = {0.84f, 0.83f, 1, 1};

// the point of the reflection texture at a point of the back
static SDL_FPoint
reflection_coord(const struct camera *camera, float u, float v) {
    // where the reflection is, depending on the rotation
    struct vec3 n = to_world(camera, vec3(0, 0, -1));
    float band = 0.8f + 1.1f * n.x + 1.1f * n.y - 0.35f * camera->sweep;
    float d = 0.6f * u + v - band;
    SDL_FPoint at = {0.5f + d / SC_PHONE3D_BACK_REFLECTION_RANGE, 0.5f};
    return at;
}

// Draw a rounded rectangle of the back (reduced by inset, like the flat faces of
// the slabs), at the given height above it, with the back texture. A light
// overlay may be added instead of the texture.
static void
draw_back_surface(struct batch *batch, const struct camera *camera,
                  SDL_Texture *texture, float left, float top, float height,
                  float hw, float hh, float radius, float power, float inset,
                  float brightness, float sheen) {
    const struct sc_phone3d_model *model = camera->model;
    struct vec3 center = back_point(model, left, top, height);
    struct vec3 normal = vec3(0, 0, -1);
    if (!is_facing(camera, center, normal)) {
        return;
    }

    struct vec3 light = normalize(vec3(-0.45f, -0.55f, 0.70f));
    struct vec3 n = to_world(camera, normal);
    float lit = fminf(1, (0.70f + 0.43f * fmaxf(0, dot(n, light)))
                         * brightness);
    SDL_Vertex rows[2][SCREEN_COLUMNS + 1];
    batch_set_texture(batch, texture);
    for (int row = 0; row < SCREEN_ROWS; ++row) {
        float y;
        float half_width;
        int from_bottom = SCREEN_ROWS - 1 - row;
        if (row <= CORNER_STEPS || from_bottom <= CORNER_STEPS) {
            // exactly the points of the outline, to not leave any gap
            int step = row <= CORNER_STEPS ? row : from_bottom;
            float nx, ny;
            get_outline_point(hw, hh, radius, power, inset, CORNER_STEPS - step,
                              &half_width, &y, &nx, &ny);
            if (row <= CORNER_STEPS) {
                y = -y;
            }
        } else {
            float t = (float) (row - CORNER_STEPS)
                    / (SCREEN_ROWS - 1 - 2 * CORNER_STEPS);
            y = (hh - radius) * (2 * t - 1);
            half_width = hw - inset;
        }

        for (int column = 0; column <= SCREEN_COLUMNS; ++column) {
            float x = half_width * (2.f * column / SCREEN_COLUMNS - 1);
            struct vec3 p = add(center, vec3(-x, y, 0));
            float u = (model->half_width - p.x) / (2 * model->half_width);
            float v = (p.y + model->half_height) / (2 * model->half_height);

            SDL_FColor color = {lit, lit, lit, 1};
            float s = u;
            float t = v;
            if (camera->skin && texture == camera->skin) {
                SDL_FPoint at = skin_coord(camera, p.x, p.y);
                s = at.x;
                t = at.y;
            }
            if (sheen > 0) {
                SDL_FPoint at = reflection_coord(camera, u, v);
                s = at.x;
                t = at.y;
                color = SHEEN;
                color.a = sheen;
            }
            SDL_FPoint sp = project(camera, p);
            rows[1][column] = vertex(sp.x, sp.y, color);
            rows[1][column].tex_coord.x = s;
            rows[1][column].tex_coord.y = t;
        }

        if (row) {
            for (int column = 0; column < SCREEN_COLUMNS; ++column) {
                batch_quad(batch, rows[0][column], rows[0][column + 1],
                           rows[1][column + 1], rows[1][column]);
            }
        }
        memcpy(rows[0], rows[1], sizeof(rows[0]));
    }
    batch_set_texture(batch, NULL);
}

static void
draw_radial_row(struct batch *batch, const SDL_Vertex *prev,
                const SDL_Vertex *row, int count, bool fan) {
    for (int i = 0; i < count; ++i) {
        int j = (i + 1) % count;
        batch_triangle(batch, prev[i], row[i], row[j]);
        if (!fan) {
            batch_triangle(batch, prev[i], row[j], prev[j]);
        }
    }
}

// A circular decal parallel to the back face, with a full-size texture.
static void
draw_back_circle(struct batch *batch, const struct camera *camera,
                 SDL_Texture *texture, float left, float top, float height,
                 float radius, float alpha) {
    struct vec3 center = back_point(camera->model, left, top, height);
    if (!texture || !is_facing(camera, center, vec3(0, 0, -1))) {
        return;
    }

    // The radial grid keeps the screen-space texture interpolation accurate
    // when the camera is viewing a large disc from the side.
    enum { SLICES = 96, RADIAL_STEPS = 8 };
    SDL_FColor white = {1, 1, 1, alpha};
    SDL_Vertex rows[2][SLICES];
    struct vec3 perimeter[SLICES];
    for (int i = 0; i < SLICES; ++i) {
        float angle = 2 * PI * i / SLICES;
        perimeter[i] = vec3(-cosf(angle), sinf(angle), 0);
    }
    batch_set_texture(batch, texture);
    for (int ring = 0; ring <= RADIAL_STEPS; ++ring) {
        SDL_Vertex *row = rows[ring & 1];
        for (int i = 0; i < SLICES; ++i) {
            struct vec3 p = mul(perimeter[i], (float) ring / RADIAL_STEPS);
            SDL_FPoint at = project(camera, add(center, mul(p, radius)));
            row[i] = vertex(at.x, at.y, white);
            row[i].tex_coord.x = 0.5f - 0.5f * p.x;
            row[i].tex_coord.y = 0.5f + 0.5f * p.y;
        }
        if (ring) {
            draw_radial_row(batch, rows[!(ring & 1)], row, SLICES, ring == 1);
        }
    }
    batch_set_texture(batch, NULL);
}

// The flash when it is lit. It lies on the back as the flash itself, so it must
// be drawn before the cameras, which can hide it.
//
// If it is under a large glass, the light is also reflected between the two
// faces of the glass: weaker images of the flash are seen deeper, so they move
// away from it when the phone is turned.
static void
draw_flash_light(struct batch *batch, const struct camera *camera,
                 const struct sc_phone3d *phone, float left, float top,
                 float height, float radius, bool under_glass) {
    float light = phone->flash_light;
    if (!light) {
        return;
    }
    radius *= SC_PHONE3D_FLASH_LIGHT_RANGE;
    if (under_glass) {
        draw_back_circle(batch, camera, phone->flash_light_texture, left, top,
                         height - 5.2f, 0.8f * radius, 0.10f * light);
        draw_back_circle(batch, camera, phone->flash_light_texture, left, top,
                         height - 2.6f, 0.9f * radius, 0.28f * light);
    }
    draw_back_circle(batch, camera, phone->flash_light_texture, left, top,
                     height, radius, light);
}

static struct vec3
get_flash_position(const struct sc_phone3d_model *model);

#define PILL_POINTS 160

// Point i of the outline of a circle or of a vertical or horizontal pill, along
// with the outward normal. The points are at the same distance from each other:
// the light changes along the straight sides too.
static void
get_pill_point(float hw, float hh, int i, float *x, float *y, float *nx,
               float *ny) {
    float radius = fminf(hw, hh);
    float side = 2 * fabsf(hh - hw); // length of the straight sides
    float arc = PI * radius;
    float at = 2 * (side + arc) * (i % PILL_POINTS) / PILL_POINTS;
    float sign = 1;
    if (at >= side + arc) { // the opposite half is the same, turned
        at -= side + arc;
        sign = -1;
    }
    // of a vertical one, from the top of its right side
    float angle = fmaxf(0, at - side) / radius;
    float px = radius * cosf(angle);
    float py = fminf(at, side) - side / 2 + radius * sinf(angle);
    float qx = cosf(angle);
    float qy = sinf(angle);
    bool vertical = hh >= hw;
    *x = sign * (vertical ? px : -py);
    *y = sign * (vertical ? py : px);
    *nx = sign * (vertical ? qx : -qy);
    *ny = sign * (vertical ? qy : qx);
}

// The light of the flash on the edge of a glass which stands on the back
//
// The edge is rounded, so it has a point which reflects the light to the viewer:
// it slides along the edge when the phone is turned. Some light also goes through
// the glass, and leaves it by the opposite edge.
static void
draw_flash_glint(struct batch *batch, const struct camera *camera, float left,
                 float top, float height, float hw, float hh,
                 const struct sc_phone3d_disc *disc) {
    struct vec3 center = back_point(camera->model, left, top, height);
    if (!camera->flash_light
            || !is_facing(camera, center, vec3(0, 0, -1))) {
        return;
    }

    struct vec3 flash = get_flash_position(camera->model);
    struct vec3 eye = to_model(camera, camera->eye);
    static const float insets[] = {-0.10f, 0.16f, 0.30f, 0.95f};
    static const float alphas[] = {0, 1, 0.45f, 0};
    SDL_Vertex previous[4];
    batch_set_texture(batch, NULL);
    for (int i = 0; i <= PILL_POINTS; ++i) {
        float x, y, nx, ny;
        get_pill_point(hw, hh, i, &x, &y, &nx, &ny);
        if (disc) {
            float radius = sc_phone3d_backs_get_disc_radius(camera->model,
                                                            atan2f(y, x));
            x = radius * nx;
            y = radius * ny;
        }
        struct vec3 edge = add(center, vec3(-x, y, 0));
        struct vec3 out = vec3(-nx, ny, 0);
        struct vec3 light = sub(flash, edge);
        light.z = 0; // it spreads over the back
        float distance = sqrtf(dot(light, light));
        light = normalize(light);
        struct vec3 half = normalize(add(light, normalize(sub(eye, edge))));
        // the part of it along the edge, where there is no reflection
        float along = dot(half, vec3(ny, nx, 0));
        float line = powf(fmaxf(0, 1 - along * along), 14);
        float near = smoothstep(-0.05f, 0.30f, dot(light, out));
        float far = smoothstep(-0.55f, -0.95f, dot(light, out));
        float glint = 1.5f * line * (near + 0.45f * far)
                    / (1 + distance * distance / 160);
        float alpha = camera->flash_light * (1 - expf(-1.6f * glint));

        SDL_Vertex current[4];
        for (int k = 0; k < 4; ++k) {
            struct vec3 p = add(edge, mul(out, -insets[k]));
            SDL_FPoint at = project(camera, p);
            current[k] = vertex(at.x, at.y, (SDL_FColor) {1, 0.95f, 0.84f,
                                                          alpha * alphas[k]});
        }
        if (i) {
            for (int k = 0; k < 3; ++k) {
                batch_quad(batch, previous[k], current[k], current[k + 1],
                           previous[k + 1]);
            }
        }
        memcpy(previous, current, sizeof(previous));
    }
}

struct lens_optics {
    float radius; // clear diameter of the first element, divided by two
    struct vec3 coating;
    // the frame of the prism of a folded camera, halved, 0 if there is none
    float frame_width;
    float frame_height;
    float barrel; // radius of the hollow cone around the lens, 0 if hidden
    // the colors of the lights reflected by the coated glasses: on the side of
    // the light, and on the opposite one
    struct vec3 high;
    struct vec3 low;
};

struct lens_ray {
    struct vec3 point;
    struct vec3 direction;
};

// Lens space uses x to the right, y down, and z out of the back glass.
static struct vec3
lens_axis(struct vec3 v) {
    return vec3(-v.x, v.y, -v.z);
}

static struct vec3
lens_refract(struct vec3 ray, struct vec3 normal, float ratio) {
    float cos_i = -dot(ray, normal);
    float cos_t2 = 1 - ratio * ratio * (1 - cos_i * cos_i);
    if (cos_t2 <= 0) {
        // Total internal reflection ends the transmitted ray.
        return vec3(0, 0, 0);
    }
    return add(mul(ray, ratio), mul(normal, ratio * cos_i - sqrtf(cos_t2)));
}

static struct vec3
lens_at_depth(struct lens_ray ray, float z) {
    float t = (z - ray.point.z) / ray.direction.z;
    return add(ray.point, mul(ray.direction, t));
}

static struct vec3
lens_reflect(struct vec3 ray, struct vec3 normal) {
    return sub(ray, mul(normal, 2 * dot(ray, normal)));
}

struct studio_sample {
    float key;
    float strip;
    float spot;
    float bounce;
};

// The reflected ray intersects the same light panels for the cover and for
// every optical element. The panels have finite size and sit in world space.
static struct studio_sample
lens_studio(const struct camera *camera, struct vec3 position, struct vec3 ray) {
    struct vec3 r = to_world(camera, lens_axis(ray));
    struct studio_sample light = {0};
    if (r.z <= 0) {
        return light;
    }

    const float panel_z = 205.f;
    struct vec3 p = add(position, mul(r, (panel_z - position.z) / r.z));
    light.key = (1 - smoothstep(42, 66, fabsf(p.x + 86)))
              * (1 - smoothstep(53, 79, fabsf(p.y + 98)));
    light.strip = (1 - smoothstep(7, 18, fabsf(p.x - 90)))
                * (1 - smoothstep(41, 68, fabsf(p.y + 19)));
    light.spot = 1 - smoothstep(12, 24, hypotf(p.x + 14, p.y + 96));
    light.bounce = (1 - smoothstep(68, 140, fabsf(p.x - 34)))
                 * (1 - smoothstep(37, 108, fabsf(p.y + 18)));
    return light;
}

static struct vec3
lens_coating(const struct camera *camera, struct vec3 position,
             struct vec3 reflected, struct vec3 coating) {
    struct studio_sample light = lens_studio(camera, position, reflected);
    float diffuse = 0.58f * light.key + 0.40f * light.strip
                  + 0.27f * light.bounce;
    float white = 0.64f * light.spot + 0.11f * light.key
                + 0.035f * light.bounce;
    return add(mul(coating, diffuse), vec3(white, white, white));
}

static float
lens_cover_reflection(const struct camera *camera, struct vec3 position,
                      struct vec3 incident) {
    struct studio_sample light = lens_studio(
        camera, position, lens_reflect(incident, vec3(0, 0, 1)));
    float grazing = 1 + incident.z;
    float fresnel = grazing * grazing * grazing * grazing * grazing;
    float alpha = (0.11f + 0.63f * fresnel)
                * (light.key + 0.46f * light.strip + 0.23f * light.spot)
                + 0.035f * light.bounce;
    return fminf(1, alpha);
}

struct lens_element {
    struct vec3 front;
    struct vec3 back;
    float coverage;
};

static float
lens_sphere_distance(struct lens_ray ray, struct vec3 center, float radius,
                     bool far) {
    struct vec3 offset = sub(ray.point, center);
    float b = dot(offset, ray.direction);
    float d = b * b - dot(offset, offset) + radius * radius;
    return d > 0 ? -b + (far ? 1 : -1) * sqrtf(d) : -1;
}

// Trace both spherical faces of a positive element. The rear face has a longer
// radius and reflects a second, differently curved image of the studio lights.
static bool
lens_element(struct lens_ray *ray, float z, float aperture,
             float curvature, struct lens_element *element) {
    float front_radius = curvature * aperture;
    struct vec3 front_center = vec3(0, 0, z - front_radius);
    float t = lens_sphere_distance(*ray, front_center, front_radius, false);
    struct vec3 hit = add(ray->point, mul(ray->direction, t));
    float r = hypotf(hit.x, hit.y) / aperture;
    if (t <= 0 || r >= 1) {
        return false;
    }

    const float ior = 1.52f;
    struct vec3 normal = mul(sub(hit, front_center), 1 / front_radius);
    element->front = lens_reflect(ray->direction, normal);
    element->back = vec3(0, 0, 0);
    element->coverage = 1 - smoothstep(0.90f, 1, r);
    struct lens_ray inside = {hit, lens_refract(ray->direction, normal, 1 / ior)};

    const float back_radius = 3.6f * aperture;
    const float thickness = 0.57f * aperture;
    struct vec3 back_center = vec3(0, 0, z - thickness + back_radius);
    t = lens_sphere_distance(inside, back_center, back_radius, true);
    struct vec3 exit = add(hit, mul(inside.direction, t));
    ray->direction = vec3(0, 0, 0);
    if (t <= 0 || hypotf(exit.x, exit.y) > aperture) {
        return true; // the element's blackened edge absorbs this ray
    }

    struct vec3 back_normal = mul(sub(back_center, exit), 1 / back_radius);
    struct lens_ray returned = {exit, lens_reflect(inside.direction, back_normal)};
    t = lens_sphere_distance(returned, front_center, front_radius, true);
    struct vec3 return_hit = add(exit, mul(returned.direction, t));
    if (t > 0 && hypotf(return_hit.x, return_hit.y) < aperture) {
        struct vec3 inward = mul(sub(front_center, return_hit), 1 / front_radius);
        element->back = lens_refract(returned.direction, inward, ior);
    }
    ray->point = exit;
    ray->direction = lens_refract(inside.direction, back_normal, ior);
    return true;
}

// Distance to an inset of the rounded rectangular prism in the optical plane.
static float
lens_prism_distance(const struct lens_optics *optics, struct vec3 point) {
    const float corner = 0.65f;
    float x = fabsf(point.x) - (optics->frame_width - corner);
    float y = fabsf(point.y) - (optics->frame_height - corner);
    return hypotf(fmaxf(0, x), fmaxf(0, y)) + fminf(0, fmaxf(x, y)) - corner;
}

static SDL_FColor
shade_lens(const struct camera *camera, const struct lens_optics *optics,
           struct vec3 eye, struct vec3 position, struct vec3 p, float window,
           bool shared_glass) {
    const struct vec3 normal = {0, 0, 1};
    const float glass_ior = 1.51f;
    struct vec3 incident = normalize(sub(p, eye));
    struct lens_ray cover = {p, lens_refract(incident, normal, 1 / glass_ior)};
    struct lens_ray ray = {lens_at_depth(cover, -0.42f), incident};
    float rr = hypotf(p.x, p.y) / window;
    float lip = bump(rr - 0.97f, 0.015f);
    float light = 0.5f - 0.33f * (p.x + p.y) / window;
    float base = 0.027f + 0.045f * lip * light;
    struct vec3 color = vec3(base, base, base + 0.006f);
    float radius = optics->radius;
    float clearance = 1;
    float first_z = -0.93f;
    float seat_z = -0.68f;
    struct vec3 seat = lens_at_depth(ray, seat_z);

    // The cone is below the cover, so its opening moves with the viewing angle.
    if (optics->barrel) {
        float r = hypotf(seat.x, seat.y);
        float bore = optics->barrel;
        float inside = 1 - smoothstep(bore - 0.055f, bore + 0.055f, r);
        float lit = r > 0.01f ? 0.5f + 0.35f * (seat.x + seat.y) / r : 0.5f;
        float cone = 0.025f + 0.14f * lit * lit
                                    * smoothstep(0.35f * bore, bore, r);
        float ledge = 0.025f * bump(r - 0.93f * bore, 0.10f);
        color = add(mul(color, 1 - inside),
                    mul(vec3(cone + ledge, cone + ledge, cone + ledge), inside));
    }

    if (optics->frame_width) {
        float d = lens_prism_distance(optics, seat);
        clearance = 1 - smoothstep(-0.26f, -0.08f, d);
        float mount = bump(d, 0.15f) * (0.030f + 0.05f * light);
        color = add(color, vec3(mount, mount, mount));

        // Unfold the 90 degree turn across the prism's diagonal mirror. The
        // subsequent spherical intersections are in that unfolded path, and
        // the rectangular entrance still clips what can be seen behind it.
        if (clearance > 0) {
            struct lens_ray prism = {
                seat, lens_refract(ray.direction, normal, 1 / glass_ior),
            };
            float travel = 0.78f + 0.16f * seat.y;
            ray.point = lens_at_depth(prism, seat_z - travel);
            first_z = seat_z - travel - 0.45f;
            struct vec3 reflected = lens_reflect(ray.direction, normal);
            struct vec3 pane = lens_coating(camera, position, reflected,
                                             optics->high);
            struct vec3 tint = add(mul(pane, 0.11f), mul(optics->coating, 0.12f));
            color = add(color, mul(tint, clearance));
        }
    }

    struct lens_element element;
    if (clearance > 0 && lens_element(&ray, first_z, radius, 1.78f, &element)) {
        struct vec3 front = lens_coating(camera, position, element.front,
                                         optics->high);
        struct vec3 back = lens_coating(camera, position, element.back,
                                        optics->low);
        float face = element.coverage * clearance;
        float edge = 1 - element.coverage;
        float polish = 0.06f * edge * (0.45f + light);
        struct vec3 glass = add(mul(optics->coating, 0.20f + 0.12f * edge),
                                add(add(front, mul(back, 0.65f)),
                                    vec3(polish, polish, polish)));
        float second_z = first_z - 0.57f * radius - 0.23f;
        if (ray.direction.z < -0.001f
                && lens_element(&ray, second_z, 0.69f * radius, 1.60f,
                                &element)) {
            struct vec3 inner = lens_coating(camera, position, element.front,
                                             optics->low);
            struct vec3 inner_back = lens_coating(camera, position, element.back,
                                                  optics->high);
            float through = element.coverage;
            glass = add(mul(glass, 1 - 0.35f * through),
                        mul(add(inner, mul(inner_back, 0.50f)), 0.69f * through));
            if (ray.direction.z < -0.001f) {
                struct vec3 stop = lens_at_depth(ray, second_z - 0.74f * radius);
                float pupil = hypotf(stop.x, stop.y) / radius;
                float aperture = 1 - smoothstep(0.17f, 0.34f, pupil);
                glass = mul(glass, 1 - 0.40f * aperture * through);
            }
        }
        color = add(mul(color, 1 - face), mul(glass, face));
    }

    // A common cover gets one continuous reflection across the entire module.
    if (!shared_glass) {
        float reflection = lens_cover_reflection(camera, position, incident);
        color = add(mul(color, 1 - reflection),
                    mul(vec3(0.84f, 0.92f, 1), reflection));
    }
    SDL_FColor result = {
        fminf(1, color.x), fminf(1, color.y), fminf(1, color.z), 1,
    };
    return result;
}

static void
draw_lens_window(struct batch *batch, const struct camera *camera,
                 float left, float top, float height, float window,
                 const struct lens_optics *optics, bool shared_glass) {
    struct vec3 center = back_point(camera->model, left, top, height);
    struct vec3 eye = lens_axis(sub(to_model(camera, camera->eye), center));
    if (eye.z <= 0) {
        return;
    }
    // Denser sampling around the barrel and the prism boundaries keeps
    // the recessed edges sharp even when the phone fills the window.
    enum { SLICES = 72, RADIAL_STEPS = 36 };
    struct vec3 perimeter[SLICES];
    for (int i = 0; i < SLICES; ++i) {
        float angle = 2 * PI * i / SLICES;
        perimeter[i] = vec3(cosf(angle), sinf(angle), 0);
    }
    float detailed = fminf(1.18f * optics->radius, 0.84f * window);
    float inner_weight = optics->frame_width ? 0.24f : 0.61f;
    batch_set_texture(batch, NULL);
    SDL_Vertex rows[2][SLICES];
    for (int ring = 0; ring <= RADIAL_STEPS; ++ring) {
        SDL_Vertex *row = rows[ring & 1];
        float t = (float) ring / RADIAL_STEPS;
        float r = t <= inner_weight ? detailed * (t / inner_weight)
                : detailed + (window - detailed) * (t - inner_weight)
                                                  / (1 - inner_weight);
        for (int i = 0; i < SLICES; ++i) {
            struct vec3 p = mul(perimeter[i], r);
            struct vec3 model = add(center, lens_axis(p));
            SDL_FPoint at = project(camera, model);
            SDL_FColor color = shade_lens(camera, optics, eye,
                                           to_world(camera, model), p, window,
                                           shared_glass);
            // Merge the recessed windows into the surrounding black glass.
            if (shared_glass) {
                color.a = 1 - smoothstep(0.90f, 1, r / window);
            }
            row[i] = vertex(at.x, at.y, color);
        }
        if (ring) {
            draw_radial_row(batch, rows[!(ring & 1)], row, SLICES, ring == 1);
        }
    }
}

// the soft shadow of a protrusion on the back
static void
draw_back_shadow(struct batch *batch, const struct camera *camera, float left,
                 float top, float height, float hw, float hh, float radius,
                 float length, float alpha) {
    // the light comes from the top left
    struct vec3 center =
        back_point(camera->model, left + length, top + length, height);
    if (!is_facing(camera, center, vec3(0, 0, -1))) {
        return;
    }

    const struct material *metal = &camera->model->frame;
    SDL_FColor color = {0.2f * metal->r, 0.1f * metal->g, 0.1f * metal->b,
                        alpha};
    struct point outline[OUTLINE_POINTS];
    for (int i = 0; i < OUTLINE_POINTS; ++i) {
        float x, y, nx, ny;
        get_outline_point(hw, hh, radius, 2, 0, i, &x, &y, &nx, &ny);
        SDL_FPoint p = project(camera, add(center, vec3(-x, y, 0)));
        outline[i].x = p.x;
        outline[i].y = p.y;
        outline[i].color = color;
    }

    struct point hull[OUTLINE_POINTS + 1];
    int count = get_convex_hull(outline, OUTLINE_POINTS, hull);
    for (int i = 1; i + 1 < count; ++i) {
        batch_triangle(batch, vertex(hull[0].x, hull[0].y, color),
                       vertex(hull[i].x, hull[i].y, color),
                       vertex(hull[i + 1].x, hull[i + 1].y, color));
    }
    draw_feather(batch, hull, count,
                 (1 + length) * camera->focal / CAMERA_DISTANCE);
}

static inline SDL_FColor
white_alpha(float alpha) {
    SDL_FColor color = {1, 1, 1, alpha};
    return color;
}

// Reflections across the single cover of a multi-camera module. The
// projected positions and view rays vary across the whole pane.
static void
draw_camera_cover(struct batch *batch, const struct camera *camera, float left,
                  float top, float height, float hw, float hh,
                  const struct sc_phone3d_disc *disc) {
    struct vec3 center = back_point(camera->model, left, top, height);
    struct vec3 eye = lens_axis(sub(to_model(camera, camera->eye), center));
    if (eye.z <= 0) {
        return;
    }

    enum { STEPS = 12 };
    struct vec3 outline[OUTLINE_POINTS];
    for (int i = 0; i < OUTLINE_POINTS; ++i) {
        float x, y, nx, ny;
        get_outline_point(hw, hh, fminf(hw, hh), 2, 0, i, &x, &y, &nx, &ny);
        if (disc) {
            float angle = atan2f(y, x);
            float radius = sc_phone3d_backs_get_disc_radius(camera->model, angle);
            x = radius * cosf(angle);
            y = radius * sinf(angle);
        }
        outline[i] = vec3(x, y, 0);
    }
    SDL_Vertex rows[2][OUTLINE_POINTS];
    batch_set_texture(batch, NULL);
    for (int step = 0; step <= STEPS; ++step) {
        float t = (float) step / STEPS;
        SDL_Vertex *row = rows[step & 1];
        for (int i = 0; i < OUTLINE_POINTS; ++i) {
            struct vec3 p = mul(outline[i], t);
            struct vec3 model = add(center, lens_axis(p));
            SDL_FPoint at = project(camera, model);
            struct vec3 ray = normalize(sub(p, eye));
            float alpha = lens_cover_reflection(camera, to_world(camera, model),
                                                ray);
            alpha *= 1 - smoothstep(0.96f, 1, t);
            row[i] = vertex(at.x, at.y, (SDL_FColor) {0.82f, 0.91f, 1, alpha});
        }
        if (step) {
            draw_radial_row(batch, rows[!(step & 1)], row, OUTLINE_POINTS,
                            step == 1);
        }
    }
    draw_flash_glint(batch, camera, left, top, height, hw, hh, disc);
}

// The glass of the camera island: reflections sweeping over it as the phone is
// rotated, and light caught by its edge
static void
draw_island_glass(struct batch *batch, const struct camera *camera) {
    struct vec3 center = back_point(camera->model, ISLAND_LEFT, ISLAND_TOP,
                                    ISLAND_HEIGHT);
    if (!is_facing(camera, center, vec3(0, 0, -1))) {
        return;
    }

    struct vec3 n = to_world(camera, vec3(0, 0, -1));
    float shift = 38 * n.x + 38 * n.y; // millimeters

    const float hw = ISLAND_HALF_WIDTH - ISLAND_CHAMFER;
    const float hh = ISLAND_HALF_HEIGHT - ISLAND_CHAMFER;

    // reflections of the lights on the flat glass, when the phone is turned
    SDL_Vertex rows[2][SCREEN_COLUMNS + 1];
    for (int row = 0; row < SCREEN_ROWS; ++row) {
        float y = hh * -cosf(PI * row / (SCREEN_ROWS - 1));
        float corner = fmaxf(0, fabsf(y) - (hh - hw));
        float half_width = sqrtf(fmaxf(0, hw * hw - corner * corner));
        for (int column = 0; column <= SCREEN_COLUMNS; ++column) {
            float x = half_width * (2.f * column / SCREEN_COLUMNS - 1);
            float d = 0.50f * x + 0.87f * y - shift;
            float wide = (d + 7) / 9.f;
            float low = (d - 17) / 7.f;
            float alpha = 0.15f * expf(-wide * wide)
                        + 0.07f * expf(-low * low)
                        + 0.10f * fmaxf(0, -y / hh); // the sky

            SDL_FPoint sp = project(camera, add(center, vec3(-x, y, 0)));
            rows[1][column] =
                vertex(sp.x, sp.y, white_alpha(alpha * camera->shine));
        }
        if (row) {
            for (int column = 0; column < SCREEN_COLUMNS; ++column) {
                batch_quad(batch, rows[0][column], rows[0][column + 1],
                           rows[1][column + 1], rows[1][column]);
            }
        }
        memcpy(rows[0], rows[1], sizeof(rows[0]));
    }

    // the edge of the glass catches the light, more on two opposite sides when
    // the phone is turned
    float theta = -0.75f * PI + 1.6f * (n.x + n.y);
    static const float insets[] = {0.28f, 0.48f, 0.74f};
    static const float alphas[] = {0, 1, 0};
    SDL_Vertex previous[3];
    for (int i = 0; i <= OUTLINE_POINTS; ++i) {
        SDL_Vertex current[3];
        for (int k = 0; k < 3; ++k) {
            float x, y, nx, ny;
            get_outline_point(ISLAND_HALF_WIDTH, ISLAND_HALF_HEIGHT,
                              ISLAND_HALF_WIDTH, 2, insets[k],
                              i % OUTLINE_POINTS, &x, &y, &nx, &ny);
            float facing = nx * cosf(theta) + ny * sinf(theta);
            float glint = 0.5f * powf(fmaxf(0, facing), 4)
                        + 0.3f * powf(fmaxf(0, -facing), 4);
            float alpha = 0.42f + camera->shine * glint;
            SDL_FPoint sp = project(camera, add(center, vec3(-x, y, 0)));
            current[k] = vertex(sp.x, sp.y, white_alpha(alpha * alphas[k]));
        }
        if (i) {
            for (int k = 0; k < 2; ++k) {
                batch_quad(batch, previous[k], current[k], current[k + 1],
                           previous[k + 1]);
            }
        }
        memcpy(previous, current, sizeof(previous));
    }
    draw_flash_glint(batch, camera, ISLAND_LEFT, ISLAND_TOP, ISLAND_HEIGHT,
                     ISLAND_HALF_WIDTH, ISLAND_HALF_HEIGHT, NULL);
}

// the cutout of the skin around a part of the back: bare metal, with the cut
// edge of the skin around it
static void
draw_back_cutout(struct batch *batch, const struct camera *camera, float left,
                 float top, float height, float radius) {
    struct vec3 center = back_point(camera->model, left, top, height + 0.01f);
    struct vec3 ax = vec3(-1, 0, 0);
    struct vec3 ay = vec3(0, 1, 0);
    struct vec3 normal = vec3(0, 0, -1);
    float cut = radius + 0.75f;
    float metal = radius + 0.55f;
    draw_decal(batch, camera, center, ax, ay, normal, cut, cut, cut,
               &camera->model->groove);
    draw_decal(batch, camera, center, ax, ay, normal, metal, metal, metal,
               &camera->model->ring);
}

// A camera barrel standing out of the back, with separate metal, a
// light-absorbing gasket, and the glass fitted inside the gasket.
static void
draw_lens(struct batch *batch, const struct camera *camera, float left,
          float top, float base, float radius, float depth, float glass_radius,
          float chamfer, const struct material *metal,
          const struct lens_optics *optics) {
    struct slab ring = get_back_part(camera->model, left, top, base, radius,
                                     radius, radius, depth, chamfer, metal);
    ring.top = metal;
    draw_slab(batch, camera, &ring);
    float height = base + depth + 0.01f;
    float gasket = fminf(radius - chamfer, glass_radius + 0.18f);
    struct vec3 center = back_point(camera->model, left, top, height);
    draw_decal(batch, camera, center, vec3(-1, 0, 0), vec3(0, 1, 0),
               vec3(0, 0, -1), gasket, gasket, gasket, &HOLE);
    if (optics) {
        draw_lens_window(batch, camera, left, top, height + 0.01f, glass_radius,
                         optics, false);
    }
    draw_flash_glint(batch, camera, left, top, height + 0.02f, glass_radius,
                     glass_radius, NULL);
}

// What is seen in the glass of the side of the camera island, at a point of its
// outline and at t, from the back (0) to its top (1). The glass is milky: what is
// behind it can not be recognized, but a light can be seen through it.
static SDL_FColor
shade_island_side(const struct camera *camera, struct vec3 point,
                  struct vec3 normal, float t) {
    struct vec3 n = to_world(camera, normal);
    struct vec3 view = normalize(sub(camera->eye, to_world(camera, point)));
    float facing = fabsf(dot(n, view));
    float above = dot(to_world(camera, vec3(0, 0, -1)), view);

    // the paint under the glass, seen through it
    const float (*back)[3] = camera->model->back_colors;
    struct vec3 paint = vec3(back[0][0] + back[1][0], back[0][1] + back[1][1],
                             back[0][2] + back[1][2]);
    paint = mul(paint, 1 / 510.f);

    // The glass bends the light: the paint is seen in the lower part, and its
    // image in the top face above it. The dark line between them moves with the
    // height of the viewer.
    float middle = fminf(0.72f, fmaxf(0.28f, 0.46f + 0.34f * above));
    float dark = bump(t - middle, 0.13f);
    float bottom = bump(t - 0.05f, 0.07f);
    float top = bump(t - 0.93f, 0.065f);
    struct vec3 milky = add(mul(paint, 0.80f), vec3(0.17f, 0.175f, 0.19f));
    struct vec3 color = mul(milky, 1 - 0.24f * dark);

    // what the polished glass reflects, more when it is seen from the side
    float fresnel = 0.04f + 0.96f * powf(1 - facing, 5);
    struct vec3 reflected = sub(mul(n, 2 * dot(n, view)), view);
    struct vec3 light = normalize(vec3(-0.45f, -0.55f, 0.70f));
    float key = smoothstep(0.55f, 0.95f, dot(reflected, light));
    float white = 0.55f * top + 0.38f * bottom + 0.35f * key
                + fresnel * (0.35f - 0.25f * reflected.y);
    white = fminf(1, white);
    color = add(mul(color, 1 - white), mul(vec3(0.97f, 0.98f, 1), white));
    // only a hint of what is behind, in the middle of the glass
    float alpha = fminf(1, 0.90f + 0.10f * fmaxf(dark, fmaxf(top, bottom))
                               + 0.10f * white);

    if (camera->flash_light) {
        // The light enters by the side near the flash, is guided between the two
        // faces, and leaves the glass by its edges
        struct vec3 away = sub(get_flash_position(camera->model), point);
        float distance = sqrtf(dot(away, away));
        float entering = fmaxf(0, dot(away, normal)) / distance;
        float guided = 1 / (1 + distance * distance / 260);
        float glow = camera->flash_light
                   * (guided * (0.30f + 0.9f * fmaxf(top, bottom))
                      + 0.55f * entering / (1 + distance * distance / 90));
        glow = 1 - expf(-1.3f * glow);
        color = add(mul(color, 1 - glow), mul(vec3(1, 0.93f, 0.78f), glow));
        // on the side away from the flash, its light is dim, spread by the glass
        // and warmer
        float through = smoothstep(0.1f, 0.8f, -dot(away, normal) / distance)
                      * camera->flash_light
                      * (0.42f * bump(away.y, 7) + 0.16f * bump(away.y, 18))
                      * (0.65f + 0.35f * bump(t - 0.5f, 0.35f));
        color = add(mul(color, 1 - through),
                    mul(vec3(1, 0.86f, 0.60f), through));
        alpha += (1 - alpha) * glow;
    }
    return (SDL_FColor) {color.x, color.y, color.z, alpha};
}

// The side of the camera island is milky glass: its far side shows faintly through
// the near one, so it is drawn first
static void
draw_island_side(struct batch *batch, const struct camera *camera, bool near) {
    // inset, height, and angle of the normal in degrees
    static const float rings[][3] = {
        {0, 0, 0}, {0, 0.13f, 0}, {0, 0.30f, 0}, {0, 0.55f, 0}, {0, 0.80f, 0},
        {0, 1.05f, 0}, {0, 1.30f, 0}, {0, 1.55f, 0}, {0, 1.80f, 0},
        {0, 2.05f, 0}, {0, 2.30f, 0}, {0.03f, 2.42f, 25}, {0.10f, 2.52f, 50},
        {ISLAND_CHAMFER, ISLAND_HEIGHT, 80},
    };
    enum { SIDE_RINGS = sizeof(rings) / sizeof(*rings) };
    SDL_Vertex previous[SIDE_RINGS];
    bool seen[SIDE_RINGS];
    batch_set_texture(batch, NULL);
    for (int i = 0; i <= PILL_POINTS; ++i) {
        float x, y, nx, ny;
        get_pill_point(ISLAND_HALF_WIDTH, ISLAND_HALF_HEIGHT, i, &x, &y, &nx,
                       &ny);
        SDL_Vertex current[SIDE_RINGS];
        bool facing[SIDE_RINGS];
        for (int k = 0; k < SIDE_RINGS; ++k) {
            struct vec3 point = back_point(camera->model, ISLAND_LEFT,
                                           ISLAND_TOP, rings[k][1]);
            float inset = rings[k][0];
            point = add(point, vec3(-(x - inset * nx), y - inset * ny, 0));
            float angle = rings[k][2] * PI / 180;
            struct vec3 normal = vec3(-nx * cosf(angle), ny * cosf(angle),
                                      -sinf(angle));
            SDL_FColor color = shade_island_side(camera, point, normal,
                                                 rings[k][1] / ISLAND_HEIGHT);
            if (!near) {
                color.a *= 0.5f;
            }
            SDL_FPoint at = project(camera, point);
            current[k] = vertex(at.x, at.y, color);
            facing[k] = is_facing(camera, point, normal);
        }
        for (int k = 0; i && k + 1 < SIDE_RINGS; ++k) {
            if ((seen[k] || facing[k]) == near) {
                batch_quad(batch, previous[k], current[k], current[k + 1],
                           previous[k + 1]);
            }
        }
        memcpy(previous, current, sizeof(previous));
        memcpy(seen, facing, sizeof(seen));
    }
}

// the main, ultra wide and 5x cameras, on their island
static void
draw_island(struct batch *batch, const struct camera *camera,
            const struct sc_phone3d *phone, bool back_visible) {
    struct slab seam = get_back_part(camera->model, ISLAND_LEFT, ISLAND_TOP, 0,
                                     ISLAND_HALF_WIDTH + 0.15f,
                                     ISLAND_HALF_HEIGHT + 0.15f,
                                     ISLAND_HALF_WIDTH + 0.15f, 0.45f, 0.1f,
                                     &camera->model->groove);

    if (back_visible) {
        draw_slab(batch, camera, &seam);
        draw_island_side(batch, camera, false);
        draw_island_side(batch, camera, true);
        draw_back_surface(batch, camera,
                          camera->skin ? camera->skin : phone->back_texture,
                          ISLAND_LEFT,
                          ISLAND_TOP, ISLAND_HEIGHT, ISLAND_HALF_WIDTH,
                          ISLAND_HALF_HEIGHT, ISLAND_HALF_WIDTH, 2,
                          ISLAND_CHAMFER, 1, 0);
        if (camera->skin) {
            for (int i = 0; i < 3; ++i) {
                draw_back_cutout(batch, camera, ISLAND_LEFT, LENS_TOPS[i],
                                 ISLAND_HEIGHT, LENS_RADIUS);
            }
        } else {
            draw_island_glass(batch, camera);
        }
    }
    static const struct lens_optics optics[] = {
        {1.92f, {0.09f, 0.12f, 0.24f}, 0, 0, 5.2f,
         {0.24f, 0.32f, 0.96f}, {0.20f, 0.40f, 0.90f}},
        {2.12f, {0.12f, 0.11f, 0.23f}, 0, 0, 5.2f,
         {0.28f, 0.34f, 1.00f}, {0.22f, 0.46f, 0.92f}},
        {2.62f, {0.09f, 0.15f, 0.26f}, 0, 0, 5.2f,
         {0.24f, 0.36f, 1.00f}, {0.20f, 0.50f, 0.92f}},
    };
    for (int i = 0; i < 3; ++i) {
        if (back_visible) {
            draw_back_shadow(batch, camera, ISLAND_LEFT, LENS_TOPS[i],
                             ISLAND_HEIGHT, LENS_RADIUS - 0.5f,
                             LENS_RADIUS - 0.5f, LENS_RADIUS - 0.5f, 0.45f,
                             0.16f);
        }
        draw_lens(batch, camera, ISLAND_LEFT, LENS_TOPS[i], ISLAND_HEIGHT,
                  LENS_RADIUS, LENS_HEIGHT, 7.95f, 0.25f, &CAMERA_TRIM,
                  &optics[i]);
    }
    if (!back_visible) {
        // the paint under its top, seen from below through the glass
        draw_decal(batch, camera,
                   back_point(camera->model, ISLAND_LEFT, ISLAND_TOP,
                              ISLAND_HEIGHT),
                   vec3(1, 0, 0), vec3(0, 1, 0), vec3(0, 0, 1),
                   ISLAND_HALF_WIDTH - ISLAND_CHAMFER,
                   ISLAND_HALF_HEIGHT - ISLAND_CHAMFER,
                   ISLAND_HALF_WIDTH - ISLAND_CHAMFER, &camera->model->ring);
        draw_island_side(batch, camera, false);
        draw_island_side(batch, camera, true);
        draw_slab(batch, camera, &seam);
    }
}

// the flash, two lenses and their island, of the Galaxy
static void
draw_galaxy_cameras(struct batch *batch, const struct camera *camera,
                    const struct sc_phone3d *phone, bool back_visible) {
    const struct sc_phone3d_model *model = camera->model;

    if (back_visible) {
        draw_back_shadow(batch, camera, ISLAND_LEFT, ISLAND_TOP, 0,
                         ISLAND_HALF_WIDTH - 0.3f, ISLAND_HALF_HEIGHT - 0.3f,
                         ISLAND_HALF_WIDTH - 0.3f, 0.45f, 0.30f);
        for (int i = 0; i < 2; ++i) {
            draw_back_shadow(batch, camera, SIDE_LENS_LEFT, LENS_TOPS[i], 0,
                             SIDE_LENS_RADIUS - 0.5f, SIDE_LENS_RADIUS - 0.5f,
                             SIDE_LENS_RADIUS - 0.5f, 0.45f, 0.24f);
        }
        if (camera->skin) {
            for (int i = 0; i < 2; ++i) {
                draw_back_cutout(batch, camera, SIDE_LENS_LEFT, LENS_TOPS[i],
                                 0, SIDE_LENS_RADIUS);
            }
            draw_back_cutout(batch, camera, SIDE_LENS_LEFT, FLASH_TOP, 0,
                             FLASH_RADIUS);
        }
        draw_back_circle(batch, camera, phone->flash_texture,
                         SIDE_LENS_LEFT, FLASH_TOP, 0, FLASH_RADIUS, 1);
        draw_flash_light(batch, camera, phone, SIDE_LENS_LEFT, FLASH_TOP, 0,
                         FLASH_RADIUS, false);
    }

    // draw the protruding groups from the farthest to the closest
    const struct vec3 centers[] = {
        back_point(model, ISLAND_LEFT, ISLAND_TOP, 0),
        back_point(model, SIDE_LENS_LEFT, LENS_TOPS[0], 0),
        back_point(model, SIDE_LENS_LEFT, LENS_TOPS[1], 0),
    };
    int order[] = {0, 1, 2};
    float distance[3];
    for (int i = 0; i < 3; ++i) {
        struct vec3 d = sub(camera->eye, to_world(camera, centers[i]));
        distance[i] = dot(d, d);
    }
    for (int i = 1; i < 3; ++i) {
        for (int j = i; j && distance[order[j]] > distance[order[j - 1]]; --j) {
            int tmp = order[j];
            order[j] = order[j - 1];
            order[j - 1] = tmp;
        }
    }

    for (int i = 0; i < 3; ++i) {
        if (order[i] == 0) {
            draw_island(batch, camera, phone, back_visible);
        } else {
            static const struct lens_optics telephoto = {
                1.49f, {0.11f, 0.14f, 0.26f}, 0, 0, 2.9f,
                {0.24f, 0.32f, 0.96f}, {0.20f, 0.44f, 0.86f},
            };
            bool sensor = order[i] == 1;
            float top = LENS_TOPS[order[i] - 1];
            draw_lens(batch, camera, SIDE_LENS_LEFT, top, 0, SIDE_LENS_RADIUS,
                      SIDE_LENS_HEIGHT, 4.28f, 0.25f, &CAMERA_TRIM,
                      sensor ? NULL : &telephoto);
            if (sensor) {
                // Two recessed infrared windows in the laser autofocus sensor.
                static const struct material ir_filter = {0.047f, 0.053f,
                                                          0.069f, 0.05f, 44,
                                                          false};
                for (int sign = -1; sign <= 1; sign += 2) {
                    struct vec3 center = back_point(
                        model, SIDE_LENS_LEFT, top + sign * 2.02f,
                        SIDE_LENS_HEIGHT + 0.03f);
                    draw_decal(batch, camera, center, vec3(-1, 0, 0),
                               vec3(0, 1, 0), vec3(0, 0, -1),
                               1.09f, 1.10f, 0.70f, &ir_filter);
                }
            }
        }
    }
}

// a flat disc or pill lying on the back, at the given height
static void
draw_back_decal(struct batch *batch, const struct camera *camera, float left,
                float top, float height, float hw, float hh,
                const struct material *mat) {
    float radius = fminf(hw, hh);
    draw_decal(batch, camera,
               back_point(camera->model, left, top, height), vec3(-1, 0, 0),
               vec3(0, 1, 0), vec3(0, 0, -1), hw, hh, radius, mat);
}

#define BAR_TOP SC_PHONE3D_BAR_TOP
#define BAR_HALF_WIDTH SC_PHONE3D_BAR_HALF_WIDTH
#define BAR_HALF_HEIGHT SC_PHONE3D_BAR_HALF_HEIGHT
#define BAR_HEIGHT 3.4f
#define BAR_CHAMFER 0.45f
#define GLASS_LEFT 28.20f
#define GLASS_HALF_WIDTH 24.10f
#define GLASS_HALF_HEIGHT 10.45f

// the camera bar of the Pixel
static void
draw_pixel_cameras(struct batch *batch, const struct camera *camera,
                   const struct sc_phone3d *phone, bool back_visible) {
    static const float lenses[] = {13.2f, 28.4f, 41.3f};
    static const float windows[] = {3.7f, 5.8f, 5.3f};
    static const struct lens_optics optics[] = {
        {1.65f, {0.13f, 0.17f, 0.21f}, 0, 0, 3.1f,
         {0.24f, 0.40f, 0.74f}, {0.52f, 0.32f, 0.62f}},
        {2.55f, {0.19f, 0.17f, 0.10f}, 0, 0, 4.9f,
         {0.66f, 0.55f, 0.32f}, {0.37f, 0.38f, 0.65f}},
        {2.42f, {0.12f, 0.10f, 0.21f}, 2.75f, 4.35f, 0,
         {0.36f, 0.24f, 0.56f}, {0.22f, 0.26f, 0.52f}},
    };
    const struct sc_phone3d_model *model = camera->model;
    float middle = model->half_width;

    struct slab bar = get_back_part(model, middle, BAR_TOP, 0, BAR_HALF_WIDTH,
                                    BAR_HALF_HEIGHT, BAR_HALF_HEIGHT,
                                    BAR_HEIGHT, BAR_CHAMFER, &model->ring);
    if (!back_visible) {
        draw_slab(batch, camera, &bar);
        return;
    }

    draw_back_shadow(batch, camera, middle, BAR_TOP, 0, BAR_HALF_WIDTH - 0.4f,
                     BAR_HALF_HEIGHT - 0.2f, BAR_HALF_HEIGHT - 0.2f, 0.45f, 0.36f);
    draw_slab(batch, camera, &bar);
    draw_back_surface(batch, camera,
                      camera->skin ? camera->skin : phone->back_texture, middle,
                      BAR_TOP, BAR_HEIGHT, BAR_HALF_WIDTH, BAR_HALF_HEIGHT,
                      BAR_HALF_HEIGHT, 2, BAR_CHAMFER, 1, 0);

    // the black glass over the lenses, in its polished rim
    draw_back_decal(batch, camera, GLASS_LEFT, BAR_TOP, BAR_HEIGHT + 0.01f,
                    GLASS_HALF_WIDTH + 0.2f, GLASS_HALF_HEIGHT + 0.2f,
                    &model->pale);
    draw_back_decal(batch, camera, GLASS_LEFT, BAR_TOP, BAR_HEIGHT + 0.02f,
                    GLASS_HALF_WIDTH, GLASS_HALF_HEIGHT, &BLACK);
    for (int i = 0; i < 3; ++i) {
        draw_lens_window(batch, camera, lenses[i], BAR_TOP, BAR_HEIGHT + 0.03f,
                         windows[i], &optics[i], true);
    }
    draw_camera_cover(batch, camera, GLASS_LEFT, BAR_TOP, BAR_HEIGHT + 0.04f,
                      GLASS_HALF_WIDTH, GLASS_HALF_HEIGHT, NULL);

    // a microphone and the laser autofocus
    draw_back_decal(batch, camera, 18.9f, BAR_TOP + 6.1f, BAR_HEIGHT + 0.03f, 0.32f,
                    0.32f, &HOLE);
    draw_back_decal(batch, camera, 48.4f, BAR_TOP, BAR_HEIGHT + 0.03f, 0.4f,
                    0.4f, &LASER);

    // the flash and the temperature sensor
    draw_back_circle(batch, camera, phone->flash_texture, 58.8f,
                     BAR_TOP - 4.65f, BAR_HEIGHT + 0.02f, 2.92f, 1);
    static const struct material temperature_window = {
        0.21f, 0.23f, 0.27f, 0.045f, 48, false,
    };
    draw_back_decal(batch, camera, 58.8f, BAR_TOP + 4.65f, BAR_HEIGHT + 0.02f,
                    2.92f, 2.92f, &temperature_window);
    draw_flash_light(batch, camera, phone, 58.8f, BAR_TOP - 4.65f,
                     BAR_HEIGHT + 0.03f, 2.8f, false);
}

#define PLATEAU_HEIGHT 2.55f
#define PLATEAU_CHAMFER 0.2f
#define PLATEAU_LENS_RADIUS 8.14f
#define PLATEAU_LENS_HEIGHT 1.88f

// The sides of the camera plateau of the iPhone, from its flat top down to the
// back, which they meet with a wide curve: they are not convex, but a ring never
// hides the ones closer to the viewer
struct slope {
    float offset; // from the outline of the flat top
    float offset_below; // the same, on its lower side
    float height; // above the back
    float angle; // of the normal, in degrees, 90 being the one of the back
};

#define SLOPES 10
#define SLOPE_WALL 2 // the antenna goes all around, between this ring and the next
static const struct slope PLATEAU_SLOPES[SLOPES] = {
    {-PLATEAU_CHAMFER, 0.00f, 2.55f, 66},
    {0.02f, 0.14f, 2.50f, 58},
    {0.12f, 0.26f, 2.42f, 36},
    {0.62f, 0.98f, 1.40f, 43},
    {0.80f, 1.12f, 1.20f, 49},
    {1.00f, 1.28f, 1.00f, 55},
    {1.42f, 1.55f, 0.70f, 61},
    {1.95f, 2.10f, 0.38f, 70},
    {2.45f, 2.90f, 0.14f, 76},
    {3.05f, 4.90f, 0.00f, 76},
};

static void
get_slope_vertex(const struct camera *camera, int ring, int i, bool wall,
                 struct mesh_vertex *out) {
    const struct slope *slope = &PLATEAU_SLOPES[ring];
    float x, y, nx, ny;
    get_outline_point(SC_PHONE3D_PLATEAU_HALF_WIDTH,
                      SC_PHONE3D_PLATEAU_HALF_HEIGHT, SC_PHONE3D_PLATEAU_RADIUS,
                      camera->model->corner_power, -slope->offset, i, &x, &y,
                      &nx, &ny);
    y += fmaxf(0, ny) * (slope->offset_below - slope->offset);

    // the slopes end in the rounded edges of the frame, or flat on the back below
    float flat = ring + 2 >= SLOPES ? fmaxf(0, ny) : 0;
    float angle = (slope->angle + flat * (90 - slope->angle)) * PI / 180;
    memset(out, 0, sizeof(*out));
    out->position = add(back_point(camera->model, SC_PHONE3D_PLATEAU_LEFT,
                                   SC_PHONE3D_PLATEAU_TOP, slope->height),
                        vec3(-x, y, 0));
    out->normal = vec3(-nx * cosf(angle), ny * cosf(angle), -sinf(angle));
    out->material = &camera->model->frame;
    out->tint = 1;
    if (wall) {
        // in the shade of the plateau on the sides away from the light
        struct vec3 n = to_world(camera, vec3(-nx, ny, 0));
        out->normal = vec3(0, 0, -1);
        out->material = &camera->model->antenna;
        out->tint = 1.28f - 0.90f * smoothstep(-0.6f, 0.75f,
                                               0.95f * n.x + 0.62f * n.y);
    }
}

static void
draw_plateau_sides(struct batch *batch, const struct camera *camera,
                   bool back_visible) {
    for (int k = 0; k + 1 < SLOPES; ++k) {
        // from the back to the top if it is seen from the back
        int ring = back_visible ? SLOPES - 2 - k : k;
        for (int i = 0; i < OUTLINE_POINTS; ++i) {
            int j = (i + 1) % OUTLINE_POINTS;
            bool wall = ring == SLOPE_WALL;
            struct mesh_vertex a, b, c, d;
            get_slope_vertex(camera, ring, i, wall, &a);
            get_slope_vertex(camera, ring, j, wall, &b);
            get_slope_vertex(camera, ring + 1, j, wall, &c);
            get_slope_vertex(camera, ring + 1, i, wall, &d);
            draw_quad(batch, camera, &a, &b, &c, &d);
        }
    }

    // the antenna, from the wall to the edges of the phone
    for (int side = -1; !camera->skin && side <= 1; side += 2) {
        for (int k = SLOPES - 2; k > SLOPE_WALL; --k) {
            struct mesh_vertex v[4];
            for (int m = 0; m < 4; ++m) {
                const struct slope *slope = &PLATEAU_SLOPES[k + (m == 1 || m == 2)];
                float angle = slope->angle * PI / 180;
                float x = SC_PHONE3D_PLATEAU_LEFT
                        - side * (SC_PHONE3D_PLATEAU_HALF_WIDTH + slope->offset);
                memset(&v[m], 0, sizeof(v[m]));
                v[m].position = back_point(camera->model, x,
                                           IPHONE_ANTENNA + (m < 2 ? -0.7f
                                                                   : 0.7f),
                                           slope->height + 0.03f);
                v[m].normal = vec3(side * cosf(angle), 0, -sinf(angle));
                v[m].material = &camera->model->antenna;
                v[m].tint = 1;
            }
            draw_quad(batch, camera, &v[0], &v[1], &v[2], &v[3]);
        }
    }
}

// the camera plateau of the iPhone, with its three lenses
static void
draw_iphone_cameras(struct batch *batch, const struct camera *camera,
                    const struct sc_phone3d *phone, bool back_visible) {
    static const float lenses[3][2] = {
        {14.37f, 14.37f}, {14.37f, 33.61f}, {32.36f, 23.99f},
    };
    static const struct lens_optics optics[] = {
        {1.17f, {0.12f, 0.13f, 0.26f}, 0, 0, 4.85f,
         {0.36f, 0.36f, 0.80f}, {0.52f, 0.40f, 0.74f}},
        {1.86f, {0.17f, 0.13f, 0.24f}, 0, 0, 3.77f,
         {0.38f, 0.36f, 0.86f}, {0.56f, 0.40f, 0.76f}},
        {3.05f, {0.14f, 0.11f, 0.24f}, 0, 0, 4.06f,
         {0.40f, 0.36f, 0.88f}, {0.54f, 0.42f, 0.78f}},
    };
    const float sensors = 58.03f;

    if (back_visible) {
        draw_plateau_sides(batch, camera, true);
        draw_back_surface(batch, camera,
                          camera->skin ? camera->skin : phone->back_texture,
                          SC_PHONE3D_PLATEAU_LEFT, SC_PHONE3D_PLATEAU_TOP,
                          PLATEAU_HEIGHT, SC_PHONE3D_PLATEAU_HALF_WIDTH,
                          SC_PHONE3D_PLATEAU_HALF_HEIGHT,
                          SC_PHONE3D_PLATEAU_RADIUS,
                          camera->model->corner_power, PLATEAU_CHAMFER, 1, 0);

        // the flash, the LiDAR scanner and a microphone
        if (camera->skin) {
            draw_back_cutout(batch, camera, sensors, 13.82f, PLATEAU_HEIGHT,
                             3.4f);
            draw_back_cutout(batch, camera, sensors, 34.16f, PLATEAU_HEIGHT,
                             3.33f);
        }
        draw_back_circle(batch, camera, phone->flash_texture, sensors,
                         13.82f, PLATEAU_HEIGHT + 0.03f, 3.4f, 1);
        draw_flash_light(batch, camera, phone, sensors, 13.82f,
                         PLATEAU_HEIGHT + 0.03f, 2.8f, false);
        draw_back_decal(batch, camera, sensors + 0.05f, 34.21f,
                        PLATEAU_HEIGHT + 0.02f, 3.36f, 3.36f,
                        &camera->model->pale);
        draw_back_decal(batch, camera, sensors, 34.16f, PLATEAU_HEIGHT + 0.03f,
                        3.3f, 3.3f, &DARK);
        draw_back_decal(batch, camera, sensors + 0.08f, 24.07f,
                        PLATEAU_HEIGHT + 0.02f, 0.52f, 0.52f,
                        &camera->model->pale);
        draw_back_decal(batch, camera, sensors, 23.99f, PLATEAU_HEIGHT + 0.03f,
                        0.5f, 0.5f, &camera->model->groove);
    }

    // from the farthest to the closest
    int order[] = {0, 1, 2};
    float distance[3];
    for (int i = 0; i < 3; ++i) {
        struct vec3 p = back_point(camera->model, lenses[i][0], lenses[i][1], 0);
        struct vec3 d = sub(camera->eye, to_world(camera, p));
        distance[i] = dot(d, d);
    }
    for (int i = 1; i < 3; ++i) {
        for (int j = i; j && distance[order[j]] > distance[order[j - 1]]; --j) {
            int tmp = order[j];
            order[j] = order[j - 1];
            order[j - 1] = tmp;
        }
    }
    for (int i = 0; i < 3; ++i) {
        const float *at = lenses[order[i]];
        if (back_visible) {
            draw_back_shadow(batch, camera, at[0], at[1], PLATEAU_HEIGHT,
                             PLATEAU_LENS_RADIUS - 0.2f,
                             PLATEAU_LENS_RADIUS - 0.2f,
                             PLATEAU_LENS_RADIUS - 0.2f, 0.9f, 0.46f);
        }
        if (back_visible && camera->skin) {
            draw_back_cutout(batch, camera, at[0], at[1], PLATEAU_HEIGHT,
                             PLATEAU_LENS_RADIUS);
        }
        draw_lens(batch, camera, at[0], at[1], PLATEAU_HEIGHT, PLATEAU_LENS_RADIUS,
                  PLATEAU_LENS_HEIGHT, 7.05f, 0.5f, &camera->model->ring,
                  &optics[order[i]]);
    }

    if (!back_visible) {
        draw_plateau_sides(batch, camera, false);
    }
}

// The cameras under a round glass: the back swells up to a ring, whose sides may
// be knurled. A band goes from each of these circles to the next one.
enum band {
    BAND_BACK, // the back itself
    BAND_METAL,
    BAND_KNURLED,
    BAND_GROOVE, // in the shade
    BAND_GAP, // black
    BAND_ACCENT,
    BAND_GLASS_EDGE, // the shaped inner edge of the OPPO bezel
};

struct circle {
    float radius;
    float height; // above the back
    float angle; // of the normal, in degrees, 90 being the one of the back
    enum band band;
};

#define MAX_CIRCLES 18

struct ring_shape {
    int teeth; // of the knurled band
    int count;
    struct circle circles[MAX_CIRCLES];
};

static const struct ring_shape XIAOMI_RING = {
    .teeth = 300,
    .count = 15,
    .circles = {
        {35.20f, 0.00f, 88, BAND_BACK},
        {33.90f, 0.12f, 78, BAND_BACK},
        {32.70f, 0.55f, 62, BAND_BACK},
        {31.80f, 1.30f, 48, BAND_BACK},
        {31.10f, 2.30f, 38, BAND_BACK},
        {30.75f, 2.95f, 58, BAND_BACK},
        {30.62f, 3.05f, 84, BAND_GROOVE},
        {30.15f, 3.06f, 84, BAND_GROOVE},
        {30.15f, 3.20f, 10, BAND_ACCENT},
        {30.40f, 3.35f, -30, BAND_ACCENT},
        {30.45f, 3.55f, 0, BAND_KNURLED},
        {30.45f, 5.20f, 0, BAND_ACCENT},
        {30.30f, 5.35f, 52, BAND_ACCENT},
        {29.80f, 5.62f, 78, BAND_METAL},
        {28.35f, 6.10f, 82, BAND_METAL},
    },
};

static const struct ring_shape VIVO_RING = {
    .teeth = 320,
    .count = 16,
    .circles = {
        {35.60f, 0.00f, 88, BAND_BACK},
        {34.30f, 0.14f, 78, BAND_BACK},
        {33.00f, 0.70f, 62, BAND_BACK},
        {32.10f, 1.60f, 48, BAND_BACK},
        {31.45f, 2.65f, 38, BAND_BACK},
        {31.10f, 3.25f, 58, BAND_BACK},
        {30.98f, 3.32f, 84, BAND_GROOVE},
        {30.85f, 3.34f, 84, BAND_GROOVE},
        {30.90f, 3.45f, 0, BAND_KNURLED},
        {30.90f, 6.45f, 0, BAND_METAL},
        {30.80f, 6.60f, 52, BAND_METAL},
        {30.44f, 6.66f, 80, BAND_GAP},
        {30.08f, 6.67f, 88, BAND_GAP},
        {30.06f, 7.45f, 0, BAND_METAL},
        {29.92f, 7.58f, 60, BAND_METAL},
        {29.35f, 7.65f, 82, BAND_METAL},
    },
};

static const struct ring_shape OPPO_RING = {
    .teeth = 280,
    .count = 14,
    .circles = {
        {34.40f, 0.00f, 88, BAND_BACK},
        {33.30f, 0.14f, 76, BAND_BACK},
        {32.20f, 0.55f, 62, BAND_BACK},
        {31.40f, 1.05f, 56, BAND_BACK},
        {31.02f, 1.36f, 70, BAND_BACK},
        {30.92f, 1.40f, 84, BAND_GROOVE},
        {30.60f, 1.42f, 0, BAND_ACCENT},
        {30.60f, 2.00f, 0, BAND_GROOVE},
        {30.75f, 2.05f, -30, BAND_KNURLED},
        {30.80f, 4.40f, 0, BAND_METAL},
        {30.70f, 4.62f, 40, BAND_METAL},
        {30.45f, 4.78f, 66, BAND_METAL},
        {29.60f, 5.30f, 76, BAND_METAL},
        {28.93f, 5.45f, 86, BAND_GLASS_EDGE},
    },
};

static const struct ring_shape *
get_ring_shape(const struct sc_phone3d_model *model) {
    switch (model->style) {
        case SC_PHONE3D_STYLE_XIAOMI:
            return &XIAOMI_RING;
        case SC_PHONE3D_STYLE_VIVO:
            return &VIVO_RING;
        default:
            assert(model->style == SC_PHONE3D_STYLE_OPPO);
            return &OPPO_RING;
    }
}

// The light on the back where it swells, compared to the light on its flat part.
// It is already painted for a phone seen straight from the back.
static float
get_swelling_light(const struct camera *camera, struct vec3 normal) {
    struct vec3 light = normalize(vec3(-0.45f, -0.55f, 0.70f));
    struct vec3 straight = vec3(-normal.x, normal.y, -normal.z);
    float painted = 0.70f + 0.43f * fmaxf(0, dot(straight, light));
    float lit =
        0.70f + 0.43f * fmaxf(0, dot(to_world(camera, normal), light));
    return fminf(1, lit / painted);
}

static void
get_circle_vertex(const struct camera *camera,
                  const struct sc_phone3d_disc *disc,
                  const struct circle *circle, float a, struct vec3 *position,
                  struct vec3 *normal) {
    float angle = circle->angle * PI / 180;
    float radius = circle->band == BAND_GLASS_EDGE
                 ? sc_phone3d_backs_get_disc_radius(camera->model, a)
                 : circle->radius;
    *position = add(back_point(camera->model, disc->left, disc->top,
                               circle->height),
                    vec3(-radius * cosf(a), radius * sinf(a), 0));
    *normal = vec3(-cosf(a) * cosf(angle), sinf(a) * cosf(angle),
                   -sinf(angle));
}

static void
draw_band(struct batch *batch, const struct camera *camera,
          const struct sc_phone3d *phone, const struct sc_phone3d_disc *disc,
          const struct circle *from, const struct circle *to, int teeth,
          float sheen) {
    const struct sc_phone3d_model *model = camera->model;
    bool knurled = from->band == BAND_KNURLED;
    bool back = from->band == BAND_BACK;
    const struct material *material = from->band == BAND_GAP ? &HOLE
                                    : from->band == BAND_GROOVE ? &model->groove
                                    : from->band == BAND_ACCENT ? &model->accent
                                    : &model->ring;
    SDL_Texture *texture = !back ? NULL
                         : sheen ? phone->back_reflection
                         : camera->skin ? camera->skin : phone->back_texture;
    batch_set_texture(batch, texture);

    int count = knurled ? 2 * teeth : 96;
    for (int i = 0; i < count; ++i) {
        const struct circle *circles[] = {from, from, to, to};
        SDL_Vertex v[4];
        struct vec3 first;
        struct vec3 facing = vec3(0, 0, 0);
        // the sides of the teeth are alternately turned to both directions
        float side = knurled ? (i & 1 ? 0.62f : -0.62f) : 0;
        for (int k = 0; k < 4; ++k) {
            float a = 2 * PI * (i + (k == 1 || k == 2)) / count;
            struct vec3 p, n;
            get_circle_vertex(camera, disc, circles[k], a, &p, &n);
            if (!k) {
                first = p;
            }
            if (knurled) {
                n = normalize(add(n, mul(vec3(sinf(a), cosf(a), 0), side)));
            }
            SDL_FColor color;
            SDL_FPoint at = {0, 0};
            if (back) {
                float lit = get_swelling_light(camera, n);
                color.r = color.g = color.b = lit;
                color.a = 1;
                at.x = (model->half_width - p.x) / (2 * model->half_width);
                at.y = (p.y + model->half_height) / (2 * model->half_height);
                if (sheen) {
                    // less of it on the slope
                    at = reflection_coord(camera, at.x, at.y);
                    color = SHEEN;
                    color.a = sheen * n.z * n.z;
                } else if (camera->skin) {
                    at = skin_coord(camera, p.x, p.y);
                }
            } else {
                color = shade(camera, material, p, n,
                              knurled && (i & 1) ? 0.62f : 1);
            }
            SDL_FPoint sp = project(camera, p);
            v[k] = vertex(sp.x, sp.y, color);
            v[k].tex_coord = at;
            facing = add(facing, n);
        }
        // the normal of the band itself, not of its curve
        struct vec3 p1, p2, p3, n;
        float a = 2 * PI * i / count;
        float b = 2 * PI * (i + 1) / count;
        get_circle_vertex(camera, disc, from, b, &p1, &n);
        get_circle_vertex(camera, disc, to, b, &p2, &n);
        get_circle_vertex(camera, disc, to, a, &p3, &n);
        struct vec3 normal = cross(sub(p2, first), sub(p3, p1));
        if (dot(normal, facing) < 0) {
            normal = mul(normal, -1);
        }
        if (is_facing(camera, first, normal)) {
            batch_quad(batch, v[0], v[1], v[2], v[3]);
        }
    }
    batch_set_texture(batch, NULL);
}

// the cameras under a round glass, of the Xiaomi, the vivo and the OPPO
static void
draw_disc_cameras(struct batch *batch, const struct camera *camera,
                  const struct sc_phone3d *phone, bool back_visible) {
    const struct sc_phone3d_model *model = camera->model;
    const struct sc_phone3d_disc *disc = sc_phone3d_backs_get_disc(model);
    const struct ring_shape *shape = get_ring_shape(model);
    float sheen = get_sheen(camera);

    // the flash is lower than the cameras, which can hide it
    if (back_visible && model->style == SC_PHONE3D_STYLE_OPPO) {
        // the flash, in the corner
        struct slab ring = get_back_part(model, 9.75f, 9.75f, 0, 4.45f, 4.45f,
                                         4.45f, 0.45f, 0.18f, &model->ring);
        ring.top = &model->ring;
        draw_slab(batch, camera, &ring);
        draw_back_circle(batch, camera, phone->flash_texture, 9.75f,
                         9.75f, 0.46f, 4.05f, 1);
        draw_flash_light(batch, camera, phone, 9.75f, 9.75f, 0.46f, 3.4f, false);
    } else if (back_visible && model->style == SC_PHONE3D_STYLE_VIVO) {
        draw_flash_light(batch, camera, phone, 7.35f, 10.7f, 0, 1.9f, false);
    }

    // from the back to the top if it is seen from the back
    for (int k = 0; k + 1 < shape->count; ++k) {
        int i = back_visible ? k : shape->count - 2 - k;
        draw_band(batch, camera, phone, disc, &shape->circles[i],
                  &shape->circles[i + 1], shape->teeth, 0);
        if (back_visible && sheen && shape->circles[i].band == BAND_BACK) {
            draw_band(batch, camera, phone, disc, &shape->circles[i],
                      &shape->circles[i + 1], shape->teeth, sheen);
        }
    }
    if (!back_visible) {
        return;
    }

    float height = shape->circles[shape->count - 1].height + 0.01f;
    draw_back_decal(batch, camera, disc->left, disc->top, height,
                    disc->radius - 1, disc->radius - 1, &BLACK);
    draw_back_circle(batch, camera, phone->camera_plate_texture, disc->left,
                     disc->top, height + 0.01f, disc->radius, 1);
    if (model->style == SC_PHONE3D_STYLE_XIAOMI) {
        draw_flash_light(batch, camera, phone, 37.5f, 14, height + 0.01f,
                         1.9f, true);
    }

    struct disc_camera {
        float x, y, window;
        struct lens_optics optics;
    };
    static const struct disc_camera xiaomi[] = {
        {50.2f, 26.9f, 6.8f, {2.85f, {0.14f, 0.13f, 0.21f}, 4.15f, 4.55f, 0,
         {0.74f, 0.50f, 0.70f}, {0.50f, 0.30f, 0.44f}}},
        {20.95f, 48.95f, 5.1f, {2.65f, {0.11f, 0.19f, 0.23f}, 0, 0, 4.6f,
         {0.55f, 0.62f, 0.95f}, {0.86f, 0.54f, 0.42f}}},
        {41.1f, 48.95f, 4.3f, {3.25f, {0.13f, 0.17f, 0.22f}, 0, 0, 0,
         {0.66f, 0.66f, 0.95f}, {0.92f, 0.60f, 0.48f}}},
        {54.45f, 48.95f, 3.1f, {1.95f, {0.16f, 0.13f, 0.18f}, 0, 0, 2.8f,
         {0.60f, 0.44f, 0.62f}, {0.80f, 0.46f, 0.48f}}},
    };
    static const struct disc_camera vivo[] = {
        {26.4f, 25.85f, 5, {1.46f, {0.14f, 0.15f, 0.21f}, 0, 0, 4.5f,
         {0.30f, 0.32f, 0.42f}, {0.30f, 0.30f, 0.36f}}},
        {50.35f, 25.85f, 6.4f, {3.5f, {0.10f, 0.15f, 0.22f}, 3.9f, 4.55f, 0,
         {0.16f, 0.40f, 0.80f}, {0.26f, 0.52f, 0.80f}}},
        {28.05f, 48.15f, 5, {3.0f, {0.12f, 0.16f, 0.22f}, 0, 0, 4.5f,
         {0.42f, 0.60f, 1.00f}, {0.55f, 0.86f, 0.80f}}},
        {48.65f, 48.15f, 5.5f, {2.6f, {0.11f, 0.13f, 0.20f}, 0, 0, 5,
         {0.40f, 0.46f, 0.80f}, {0.48f, 0.62f, 0.90f}}},
    };
    static const struct disc_camera oppo[] = {
        {38.5f, 19.7f, 5.7f, {4.8f, {0.12f, 0.21f, 0.17f}, 0, 0, 0,
         {0.40f, 0.56f, 1.00f}, {0.40f, 0.90f, 0.66f}}},
        {19.25f, 40.4f, 5.9f, {3.75f, {0.11f, 0.17f, 0.21f}, 3.8f, 4.55f, 0,
         {0.28f, 0.34f, 1.00f}, {0.26f, 0.56f, 0.44f}}},
        {57.6f, 38.1f, 5.0f, {2.55f, {0.16f, 0.19f, 0.16f}, 3.2f, 3.55f, 0,
         {0.50f, 0.50f, 0.74f}, {0.42f, 0.62f, 0.46f}}},
        {38.4f, 59.f, 4.2f, {1.8f, {0.14f, 0.14f, 0.20f}, 0, 0, 3.8f,
         {0.36f, 0.40f, 0.76f}, {0.56f, 0.54f, 0.68f}}},
    };
    const struct disc_camera *optics = model->style == SC_PHONE3D_STYLE_XIAOMI
                                  ? xiaomi
                                  : model->style == SC_PHONE3D_STYLE_VIVO
                                  ? vivo : oppo;
    for (int i = 0; i < 4; ++i) {
        const struct disc_camera *at = &optics[i];
        draw_lens_window(batch, camera, at->x, at->y, height + 0.02f,
                         at->window, &at->optics, true);
    }

    draw_camera_cover(batch, camera, disc->left, disc->top, height + 0.03f,
                      disc->radius, disc->radius, disc);
}

// the three cameras of the Nothing, each one standing out of the glass
static void
draw_nothing_cameras(struct batch *batch, const struct camera *camera,
                     const struct sc_phone3d *phone, bool back_visible) {
    static const float lenses[3][3] = {
        {10.4f, 17.5f, 6.7f}, {14.95f, 38.6f, 7.3f}, {37.75f, 38.6f, 7.3f},
    };
    static const struct lens_optics optics[] = {
        {1.95f, {0.10f, 0.15f, 0.18f}, 3, 4.35f, 0,
         {0.35f, 0.49f, 0.72f}, {0.31f, 0.52f, 0.58f}},
        {2.00f, {0.07f, 0.18f, 0.22f}, 0, 0, 4.4f,
         {0.16f, 0.70f, 0.83f}, {0.21f, 0.58f, 0.68f}},
        {2.20f, {0.10f, 0.14f, 0.24f}, 0, 0, 4,
         {0.29f, 0.48f, 0.91f}, {0.58f, 0.52f, 0.71f}},
    };
    if (back_visible) {
        draw_flash_light(batch, camera, phone, 37.7f, 15.2f, 0, 2.35f, true);
    }
    for (int i = 0; i < 3; ++i) {
        const float *at = lenses[i];
        if (back_visible && camera->skin) {
            draw_back_cutout(batch, camera, at[0], at[1], 0, at[2]);
        }
        const float foot = 0.53f;
        struct slab base = get_back_part(camera->model, at[0], at[1], 0, at[2],
                                         at[2], at[2], foot, 0.14f,
                                         &camera->model->frame);
        draw_slab(batch, camera, &base);
        draw_lens(batch, camera, at[0], at[1], foot, at[2] - 0.07f,
                  camera->model->protrusion - foot, at[2] - 0.35f, 0.22f,
                  &camera->model->ring, &optics[i]);
    }
}

// the middle of the flash, on the back
static struct vec3
get_flash_position(const struct sc_phone3d_model *model) {
    switch (model->style) {
        case SC_PHONE3D_STYLE_GALAXY:
            return back_point(model, SIDE_LENS_LEFT, FLASH_TOP, 0);
        case SC_PHONE3D_STYLE_PIXEL:
            return back_point(model, 58.8f, BAR_TOP - 4.65f, BAR_HEIGHT);
        case SC_PHONE3D_STYLE_IPHONE:
            return back_point(model, 58.03f, 13.82f, PLATEAU_HEIGHT);
        case SC_PHONE3D_STYLE_NOTHING:
            return back_point(model, 37.7f, 15.2f, 0);
        case SC_PHONE3D_STYLE_XIAOMI:
            return back_point(model, 37.5f, 14, model->protrusion);
        case SC_PHONE3D_STYLE_VIVO:
            return back_point(model, 7.35f, 10.7f, 0);
        default:
            return back_point(model, 9.75f, 9.75f, 0.46f);
    }
}

// everything on the back: glass, flash and cameras
static void
draw_back(struct batch *batch, const struct camera *camera,
          const struct sc_phone3d *phone, bool back_visible) {
    const struct sc_phone3d_model *model = camera->model;

    if (back_visible) {
        const float hw = model->half_width;
        const float hh = model->half_height;
        const float inset = get_frame_profile(model)[0].inset;
        draw_back_surface(batch, camera,
                          camera->skin ? camera->skin : phone->back_texture,
                          hw, hh, 0, hw, hh, model->radius, model->corner_power,
                          inset, 1, 0);

        // a reflection moving with the rotation
        float sheen = get_sheen(camera);
        if (sheen) {
            draw_back_surface(batch, camera, phone->back_reflection,
                              hw, hh, 0, hw, hh, model->radius,
                              model->corner_power, inset, 1, sheen);
        }
    }

    switch (model->style) {
        case SC_PHONE3D_STYLE_GALAXY:
            draw_galaxy_cameras(batch, camera, phone, back_visible);
            break;
        case SC_PHONE3D_STYLE_PIXEL:
            draw_pixel_cameras(batch, camera, phone, back_visible);
            break;
        case SC_PHONE3D_STYLE_NOTHING:
            draw_nothing_cameras(batch, camera, phone, back_visible);
            break;
        case SC_PHONE3D_STYLE_XIAOMI:
        case SC_PHONE3D_STYLE_VIVO:
        case SC_PHONE3D_STYLE_OPPO:
            draw_disc_cameras(batch, camera, phone, back_visible);
            break;
        default:
            assert(model->style == SC_PHONE3D_STYLE_IPHONE);
            draw_iphone_cameras(batch, camera, phone, back_visible);
            break;
    }
}

#define KEY_INSET 0.3f // the keys start inside the frame

// a key on a side, its position and length from the top edge
static struct slab
get_key(const struct sc_phone3d_model *model, int side, float top,
        float length, float width, float depth) {
    struct slab slab = {
        .origin = {side * (model->half_width - KEY_INSET),
                   top + length / 2 - model->half_height, 0},
        .ax = {0, 0, 1},
        .ay = {0, 1, 0},
        .az = {side, 0, 0},
        .hw = width / 2,
        .hh = length / 2,
        .radius = width / 2 - 0.01f,
        .depth = depth,
        .chamfer = 0.22f,
        .top = &model->button,
        .bottom = &model->button,
        .side = &model->button,
    };
    return slab;
}

#define MAX_AREAS (2 * SC_PHONE3D_MAX_KEYS)

struct button_area {
    enum sc_phone3d_part part;
    int side;
    struct slab slab;
};

// the areas to click, larger than the keys themselves
static int
get_button_areas(const struct sc_phone3d_model *model,
                 struct button_area *areas) {
    const float width = 2.72f;
    const float depth = 2.4f;
    int count = 0;
    for (int i = 0; i < model->key_count; ++i) {
        const struct sc_phone3d_key *key = &model->keys[i];
        if (key->part == SC_PHONE3D_BODY) {
            continue;
        }
        if (key->rocker) {
            float half = key->length / 2;
            areas[count].part = SC_PHONE3D_VOLUME_UP;
            areas[count].side = key->side;
            areas[count++].slab =
                get_key(model, key->side, key->top, half, width, depth);
            areas[count].part = SC_PHONE3D_VOLUME_DOWN;
            areas[count].side = key->side;
            areas[count++].slab =
                get_key(model, key->side, key->top + half, half, width,
                        depth);
        } else {
            areas[count].part = key->part;
            areas[count].side = key->side;
            areas[count++].slab =
                get_key(model, key->side, key->top, key->length, width,
                        depth);
        }
    }
    return count;
}

static bool
is_side_visible(const struct camera *camera, int side) {
    float x = side * camera->model->half_width;
    return is_facing(camera, vec3(x, 0, 0), vec3(side, 0, 0));
}

// the piece of skin laminated on a key, continuing the artwork
static void
draw_key_skin(struct batch *batch, const struct camera *camera, int side,
              float top, float length, float width, float depth) {
    const struct sc_phone3d_model *model = camera->model;
    float x = side * (model->half_width - KEY_INSET + depth + 0.01f);
    float y = top + length / 2 - model->half_height;
    if (!is_facing(camera, vec3(x, y, 0), vec3(side, 0, 0))) {
        return;
    }

    // length of the profile up to the flat part of the frame
    float flat = 0;
    const struct ring *profile = get_frame_profile(model);
    for (int k = 1; k <= 7; ++k) {
        flat += hypotf(profile[k].inset - profile[k - 1].inset,
                       profile[k].height - profile[k - 1].height);
    }
    float edge = model->half_width - profile[0].inset + flat
               + (model->depth / 2 - profile[7].height);

    struct mesh_vertex rim[OUTLINE_POINTS];
    for (int i = 0; i < OUTLINE_POINTS; ++i) {
        float z, dy, nz, ny;
        get_outline_point(width / 2 - 0.22f, length / 2 - 0.22f,
                          width / 2 - 0.23f, 2, 0, i, &z, &dy, &nz, &ny);
        struct mesh_vertex *v = &rim[i];
        v->position = vec3(x, y + dy, z);
        v->normal = vec3(side, 0, 0);
        v->material = &model->button;
        v->tint = 1;
        v->back = 0;
        v->skinned = true;
        v->skin_x = side * (edge + z);
        v->skin_y = y + dy;
    }

    struct mesh_vertex center = rim[0];
    center.position = vec3(x, y, 0);
    center.skin_x = side * edge;
    center.skin_y = y;
    for (int i = 0; i < OUTLINE_POINTS; ++i) {
        draw_triangle(batch, camera, &center, &rim[i],
                      &rim[(i + 1) % OUTLINE_POINTS]);
    }
    batch_flush_overlay(batch);
    batch_set_texture(batch, NULL);
}

// a touch surface level with the frame, in a chamfered recess
static void
draw_flush_key(struct batch *batch, const struct camera *camera,
               const struct sc_phone3d_key *key, struct vec3 center) {
    static const float margins[] = {0.42f, 0.24f, 0.06f, -0.04f};
    const struct sc_phone3d_model *model = camera->model;
    const struct material *materials[] = {
        &model->antenna, &model->pale, &HOLE,
        key->accent ? &model->accent : &model->button,
    };
    for (int i = 0; i < 4; ++i) {
        float hw = key->width / 2 + margins[i];
        draw_decal(batch, camera, center, vec3(0, 0, 1), vec3(0, 1, 0),
                   vec3(key->side, 0, 0), hw, key->length / 2 + margins[i],
                   hw - 0.01f, materials[i]);
    }
}

// the keys of one side of the phone
static void
draw_keys(struct batch *batch, const struct camera *camera,
          const struct sc_phone3d *phone, int side) {
    const struct sc_phone3d_model *model = camera->model;
    bool volume_pressed = phone->pressed == SC_PHONE3D_VOLUME_UP
                       || phone->pressed == SC_PHONE3D_VOLUME_DOWN;

    for (int i = 0; i < model->key_count; ++i) {
        const struct sc_phone3d_key *key = &model->keys[i];
        if (key->side != side) {
            continue;
        }

        struct vec3 center =
            vec3(side * model->half_width,
                 key->top + key->length / 2 - model->half_height, 0);
        struct vec3 normal = vec3(side, 0, 0);
        if (camera->skin) {
            draw_decal(batch, camera, center, vec3(0, 0, 1), vec3(0, 1, 0),
                       normal, key->width / 2 + 0.36f, key->length / 2 + 0.36f,
                       key->width / 2 + 0.35f, &model->frame);
        }
        if (!key->protrusion) {
            draw_flush_key(batch, camera, key, center);
            continue;
        }
        draw_decal(batch, camera, center, vec3(0, 0, 1), vec3(0, 1, 0),
                   normal, key->width / 2 + 0.16f, key->length / 2 + 0.16f,
                   key->width / 2 + 0.15f, &model->groove);

        bool pressed = key->rocker ? volume_pressed
                     : key->part != SC_PHONE3D_BODY
                       && phone->pressed == key->part;
        float depth = KEY_INSET + key->protrusion - (pressed ? 0.23f : 0);
        struct slab slab = get_key(model, side, key->top, key->length,
                                   key->width, depth);
        draw_slab(batch, camera, &slab);
        if (camera->skin) {
            draw_key_skin(batch, camera, side, key->top, key->length,
                          key->width, depth);
        }
    }
}

// the top of the S Pen, in the bottom left corner
static void
draw_s_pen(struct batch *batch, const struct camera *camera) {
    struct slab cap = {
        .origin = {-30.f, camera->model->half_height - 0.95f, 0},
        .ax = {1, 0, 0},
        .ay = {0, 0, 1},
        .az = {0, 1, 0},
        .hw = 2.9f,
        .hh = 2.25f,
        .radius = 2.2f,
        .depth = 1.f,
        .chamfer = 0.3f,
        .top = &camera->model->button,
        .bottom = &camera->model->button,
        .side = &camera->model->groove,
    };
    draw_slab(batch, camera, &cap);
}

enum edge {
    EDGE_LEFT,
    EDGE_RIGHT,
    EDGE_TOP,
    EDGE_BOTTOM,
};

// An antenna line across the frame, following its curves, at this position along
// a straight part of the edge (in model coordinates)
static void
draw_antenna(struct batch *batch, const struct camera *camera, enum edge edge,
             float position, float half_width) {
    const struct sc_phone3d_model *model = camera->model;
    const struct ring *profile = get_frame_profile(model);
    // between the grooves around the glasses
    int first = model->style == SC_PHONE3D_STYLE_IPHONE ? 0
              : model->style == SC_PHONE3D_STYLE_GALAXY
                || model->style == SC_PHONE3D_STYLE_PIXEL ? 4 : 2;
    int last = 14;
    const float lift = 0.02f;

    for (int k = first; k < last; ++k) {
        struct mesh_vertex v[4];
        for (int i = 0; i < 4; ++i) {
            const struct ring *r = &profile[k + (i == 1 || i == 2)];
            float along = position + (i < 2 ? -half_width : half_width);
            float angle = r->angle * PI / 180;
            float out = lift * cosf(angle) - r->inset;
            float z = r->height * get_profile_scale(profile, model->depth)
                    - model->depth / 2 + lift * sinf(angle);
            memset(&v[i], 0, sizeof(v[i]));
            if (edge == EDGE_LEFT || edge == EDGE_RIGHT) {
                float side = edge == EDGE_RIGHT ? 1 : -1;
                v[i].position =
                    vec3(side * (model->half_width + out), along, z);
                v[i].normal = vec3(side * cosf(angle), 0, sinf(angle));
            } else {
                float side = edge == EDGE_BOTTOM ? 1 : -1;
                v[i].position =
                    vec3(along, side * (model->half_height + out), z);
                v[i].normal = vec3(0, side * cosf(angle), sinf(angle));
            }
            v[i].material = &model->antenna;
            v[i].tint = r->tint;
        }
        draw_quad(batch, camera, &v[0], &v[1], &v[2], &v[3]);
    }
}

// a tray level with the frame, and the hole to eject it
static void
draw_sim_tray(struct batch *batch, const struct camera *camera,
              struct vec3 center, struct vec3 ax, struct vec3 ay,
              struct vec3 normal, float half_length, float half_width,
              float hole) {
    const struct sc_phone3d_model *model = camera->model;
    draw_decal(batch, camera, center, ax, ay, normal, half_length + 0.08f,
               half_width + 0.08f, half_width + 0.07f, &model->groove);
    draw_decal(batch, camera, center, ax, ay, normal, half_length - 0.05f,
               half_width - 0.05f, half_width - 0.06f, &model->frame);
    draw_decal(batch, camera, add(center, mul(ax, hole)), ax, ay, normal, 0.5f,
               0.5f, 0.5f, &HOLE);
}

// the earpiece, a slot between the frame and the front glass, from an inset and
// a height of the frame profile to others
static void
draw_earpiece(struct batch *batch, const struct camera *camera,
              float half_width, float inset, float height, float glass_inset,
              float glass_height) {
    const struct sc_phone3d_model *model = camera->model;
    struct vec3 a = vec3(0, inset - model->half_height,
                         height - model->depth / 2);
    struct vec3 b = vec3(0, glass_inset - model->half_height,
                         glass_height - model->depth / 2);
    struct vec3 along = normalize(sub(b, a));
    float half = hypotf(b.y - a.y, b.z - a.z) / 2;
    draw_decal(batch, camera, mul(add(a, b), 0.5f), vec3(1, 0, 0), along,
               vec3(0, -along.z, along.y), half_width, half, 0.95f * half,
               &HOLE);
}

// The openings of the other phones, their positions being measured from the left
// edge (for the top and the bottom) or from the top edge, as seen from the back.
// They are 0 if there is none.
struct openings {
    float top_antennas[2];
    float bottom_antennas[2];
    float left_antennas[3];
    float right_antennas[3];
    float antenna_half_width;
    float side_antenna_half_width;
    float sim; // at the bottom
    float microphone; // at the bottom
    float speaker;
    int speaker_holes; // 0 for one slot
    float top_microphone;
    float infrared; // at the top
};

static const struct openings *
get_openings(const struct sc_phone3d_model *model) {
    static const struct openings nothing = {
        {17.25f, 58.35f}, {29.55f, 46.05f}, {32.8f, 57, 111.5f},
        {39.6f, 118, 0}, 0.75f, 0.5f, 58.2f, 25.4f, 17.2f, 0, 48, 0,
    };
    static const struct openings xiaomi = {
        {20.9f, 54}, {31.2f, 44.1f}, {31.9f, 120.6f, 0}, {31.9f, 120.6f, 0},
        0.42f, 0.42f, 56.6f, 28.6f, 18.4f, 6, 27.5f, 47,
    };
    static const struct openings vivo = {
        {20, 56.8f}, {30.4f, 46.4f}, {15.7f, 53.9f, 92.3f},
        {15.7f, 92.3f, 0}, 0.4f, 0.4f, 57.6f, 28, 18.6f, 6, 30, 47.6f,
    };
    static const struct openings oppo = {
        {20, 57}, {31, 45}, {27.5f, 53.5f, 0}, {27.5f, 135.6f, 0}, 0.42f,
        0.42f, 57.8f, 28.4f, 18.4f, 6, 30, 47.6f,
    };
    switch (model->style) {
        case SC_PHONE3D_STYLE_NOTHING:
            return &nothing;
        case SC_PHONE3D_STYLE_XIAOMI:
            return &xiaomi;
        case SC_PHONE3D_STYLE_VIVO:
            return &vivo;
        default:
            assert(model->style == SC_PHONE3D_STYLE_OPPO);
            return &oppo;
    }
}

static void
draw_body_details(struct batch *batch, const struct camera *camera) {
    const struct sc_phone3d_model *model = camera->model;
    const float hw = model->half_width;
    const float hh = model->half_height;

    struct vec3 x = vec3(1, 0, 0);
    struct vec3 y = vec3(0, 1, 0);
    struct vec3 z = vec3(0, 0, 1);
    struct vec3 up = vec3(0, -1, 0);

#define BOTTOM(X, HW, HH, R, MAT) \
    draw_decal(batch, camera, vec3(X, hh, 0), x, z, y, HW, HH, R, MAT)
#define TOP(X, HW, HH, R, MAT) \
    draw_decal(batch, camera, vec3(X, -hh, 0), x, z, up, HW, HH, R, MAT)
#define ANTENNA(EDGE, POSITION, HALF_WIDTH) \
    if (!camera->skin) { /* they are covered by a skin */ \
        draw_antenna(batch, camera, EDGE, POSITION, HALF_WIDTH); \
    }

    if (model->style == SC_PHONE3D_STYLE_GALAXY) {
        if (camera->skin) {
            // the cutouts around the ports and the microphones
            BOTTOM(-17.5f, 5.6f, 1.15f, 1.15f, &model->frame);
            BOTTOM(0, 5.6f, 2.45f, 2.45f, &model->frame);
            BOTTOM(7.7f, 1.1f, 1.1f, 1.1f, &model->frame);
            BOTTOM(17.2f, 8.4f, 2.05f, 2.05f, &model->frame);
            TOP(-9, 1.15f, 1.15f, 1.15f, &model->frame);
            TOP(11, 1.15f, 1.15f, 1.15f, &model->frame);
        }

        draw_earpiece(batch, camera, 5.f, 1.08f, 7.65f, 1.42f, 7.86f);
        for (int side = 0; side < 2; ++side) {
            enum edge edge = side ? EDGE_RIGHT : EDGE_LEFT;
            ANTENNA(edge, 14.9f - hh, 0.4f);
            ANTENNA(edge, hh - 14.2f, 0.4f);
        }
        ANTENNA(EDGE_TOP, -12.25f, 0.4f);
        ANTENNA(EDGE_BOTTOM, -25.6f, 0.4f);
        ANTENNA(EDGE_BOTTOM, 26.05f, 0.4f);

        // speaker, microphone and SIM tray
        BOTTOM(-17.5f, 5.1f, 0.65f, 0.65f, &HOLE);
        BOTTOM(7.7f, 0.6f, 0.6f, 0.6f, &HOLE);
        draw_sim_tray(batch, camera, vec3(17.2f, hh, 0), x, z, y, 7.6f, 1.35f,
                      6.2f);
        TOP(-9, 0.6f, 0.6f, 0.6f, &HOLE);
        TOP(11, 0.6f, 0.6f, 0.6f, &HOLE);
    } else if (model->style == SC_PHONE3D_STYLE_PIXEL) {
        draw_earpiece(batch, camera, 5.f, 1.30f, 8.44f, 1.70f, 8.57f);
        for (int side = 0; side < 2; ++side) {
            enum edge edge = side ? EDGE_RIGHT : EDGE_LEFT;
            ANTENNA(edge, 24.6f - hh, 0.45f);
            ANTENNA(edge, hh - 15.4f, 0.45f);
        }
        ANTENNA(EDGE_TOP, 0, 0.45f);
        ANTENNA(EDGE_BOTTOM, 8.1f, 0.45f);

        // the speaker and its twin, a microphone, and the SIM tray
        BOTTOM(-17.7f, 5.6f, 0.85f, 0.85f, &HOLE);
        BOTTOM(17.7f, 5.6f, 0.85f, 0.85f, &HOLE);
        TOP(18.4f, 0.5f, 0.5f, 0.5f, &HOLE);
        draw_sim_tray(batch, camera, vec3(-15.5f, -hh, 0), x, z, up, 7.6f, 1.35f,
                      -6.2f);
    } else if (sc_phone3d_backs_is_detailed(model)) {
        const struct openings *o = get_openings(model);
        const struct ring *profile = get_frame_profile(model);
        const struct ring *rim = &profile[FRAME_RINGS - 4];
        draw_earpiece(batch, camera, 6.f, rim[0].inset + 0.05f,
                      rim[0].height * get_profile_scale(profile, model->depth),
                      rim[1].inset + 0.1f,
                      rim[1].height * get_profile_scale(profile, model->depth));
        for (int i = 0; i < 2; ++i) {
            ANTENNA(EDGE_TOP, hw - o->top_antennas[i], o->antenna_half_width);
            ANTENNA(EDGE_BOTTOM, hw - o->bottom_antennas[i],
                    o->antenna_half_width);
        }
        for (int i = 0; i < 3; ++i) {
            // the left side seen from the back is the right one of the phone
            if (o->left_antennas[i]) {
                ANTENNA(EDGE_RIGHT, o->left_antennas[i] - hh,
                        o->side_antenna_half_width);
            }
            if (o->right_antennas[i]) {
                ANTENNA(EDGE_LEFT, o->right_antennas[i] - hh,
                        o->side_antenna_half_width);
            }
        }

        draw_sim_tray(batch, camera, vec3(hw - o->sim, hh, 0), x, z, y, 7.4f,
                      1.35f, -6.1f);
        BOTTOM(hw - o->microphone, 0.55f, 0.55f, 0.55f, &HOLE);
        if (o->speaker_holes) {
            for (int i = 0; i < o->speaker_holes; ++i) {
                float shift = 2.1f * (i - (o->speaker_holes - 1) / 2.f);
                BOTTOM(hw - o->speaker + shift, 0.62f, 0.62f, 0.62f, &HOLE);
            }
        } else {
            BOTTOM(hw - o->speaker, 5.4f, 0.75f, 0.75f, &HOLE);
        }
        TOP(hw - o->top_microphone, 0.5f, 0.5f, 0.5f, &HOLE);
        if (o->infrared) {
            TOP(hw - o->infrared, 1.5f, 1.05f, 1.05f, &DARK);
        }
    } else {
        draw_earpiece(batch, camera, 13.69f, 0.70f, 8.36f, 1.25f, 8.68f);
        for (int side = 0; side < 2; ++side) {
            enum edge edge = side ? EDGE_RIGHT : EDGE_LEFT;
            ANTENNA(edge, IPHONE_ANTENNA - hh, 0.7f);
            ANTENNA(edge, hh - IPHONE_ANTENNA, 0.7f);
        }

        // speaker and microphone holes, and the screws around the USB port
        for (int i = 0; i < 5; ++i) {
            BOTTOM(-20.525f + 2.255f * i, 0.53f, 0.53f, 0.53f, &HOLE);
            BOTTOM(11.505f + 2.255f * i, 0.53f, 0.53f, 0.53f, &HOLE);
        }
        for (int side = -1; side <= 1; side += 2) {
            BOTTOM(side * 6.925f, 0.80f, 0.80f, 0.80f, &model->groove);
            BOTTOM(side * 6.925f, 0.70f, 0.70f, 0.70f, &model->pale);
            BOTTOM(side * 6.925f, 0.32f, 0.32f, 0.32f, &HOLE);
        }
        draw_sim_tray(batch, camera, vec3(-hw, 114.19f - hh, 0), y, z,
                      vec3(-1, 0, 0), 8.05f, 1.28f, -6.7f);
    }

    // the USB port, with its tongue
    BOTTOM(0, 4.75f, 1.82f, 1.81f, &model->pale);
    BOTTOM(0, 4.5f, 1.57f, 1.56f, &HOLE);
    BOTTOM(0, 3.35f, 0.35f, 0.34f, &DARK);
#undef BOTTOM
#undef TOP
#undef ANTENNA
}

// a spot on the front, fading out from its center
static void
draw_front_glint(struct batch *batch, const struct camera *camera,
                 struct vec3 center, float radius, const float color[3]) {
    SDL_FPoint s = project(camera, center);
    SDL_Vertex middle = vertex(s.x, s.y, (SDL_FColor) {color[0], color[1],
                                                       color[2], 1});
    SDL_FColor edge = {color[0], color[1], color[2], 0};
    SDL_Vertex previous = middle;
    for (int i = 0; i <= OUTLINE_POINTS; ++i) {
        float x, y, nx, ny;
        get_outline_point(radius, radius, radius, 2, 0, i % OUTLINE_POINTS,
                          &x, &y, &nx, &ny);
        SDL_FPoint p = project(camera, add(center, vec3(x, y, 0)));
        SDL_Vertex current = vertex(p.x, p.y, edge);
        if (i) {
            batch_triangle(batch, middle, previous, current);
        }
        previous = current;
    }
}

// the punch hole of the front camera, or the Dynamic Island
static void
draw_front_camera(struct batch *batch, const struct camera *camera) {
    struct vec3 x = vec3(1, 0, 0);
    struct vec3 y = vec3(0, 1, 0);
    struct vec3 z = vec3(0, 0, 1);
    const struct sc_phone3d_model *model = camera->model;
    struct vec3 center =
        vec3(0, model->cutout_top - model->half_height, model->depth / 2);
    float hw = model->cutout_half_width;
    float hh = model->cutout_half_height;
    draw_decal(batch, camera, center, x, y, z, hw, hh, hh, &HOLE);
    // the camera is at the right end of the island
    center.x = hw - hh;
    const struct sc_phone3d_front_lens *lens = &model->front_lens;
    struct material rim = {lens->rim, lens->rim, lens->rim, 0.10f, 80, false};
    float r = lens->rim_radius;
    draw_decal(batch, camera, center, x, y, z, r, r, r, &rim);
    r -= 0.08f;
    draw_decal(batch, camera, center, x, y, z, r, r, r, &HOLE);
    struct material glass = {lens->color[0], lens->color[1], lens->color[2],
                             0.10f, 80, false};
    r = lens->radius;
    draw_decal(batch, camera, center, x, y, z, r, r, r, &glass);
    for (unsigned i = 0; i < ARRAY_LEN(lens->glints); ++i) {
        const struct sc_phone3d_glint *glint = &lens->glints[i];
        draw_front_glint(batch, camera, add(center, vec3(glint->x, glint->y, 0)),
                         glint->radius, glint->color);
    }
}

// half of the width of the display at the height y, following its corners
static float
get_display_half_width(const struct sc_phone3d_model *model, float y) {
    float hw = model->display_width / 2;
    float r = model->display_radius;
    float dy = fabsf(y) - (model->display_height / 2 - r);
    if (dy <= 0) {
        return hw;
    }
    float power = model->corner_power;
    float t = 1 - powf(fminf(1, dy / r), power);
    return hw - r + r * powf(t, 1 / power);
}

// is the model point (x, y) of the front face on the displayed content?
static bool
is_in_screen(const struct sc_phone3d *phone, float x, float y) {
    float half_width = phone->landscape ? phone->content_height / 2
                                        : phone->content_width / 2;
    float half_height = phone->landscape ? phone->content_width / 2
                                         : phone->content_height / 2;
    return fabsf(y) <= fminf(half_height, phone->model->display_height / 2)
        && fabsf(x) <= fminf(half_width,
                             get_display_half_width(phone->model, y));
}

// the content is centered on the display, with (almost) its own aspect ratio
static void
model_to_content(const struct sc_phone3d *phone, float x, float y, float *u,
                 float *v) {
    if (phone->landscape) {
        *u = y / phone->content_width + 0.5f;
        *v = -x / phone->content_height + 0.5f;
    } else {
        *u = x / phone->content_width + 0.5f;
        *v = y / phone->content_height + 0.5f;
    }
}

static void
content_to_model(const struct sc_phone3d *phone, float u, float v, float *x,
                 float *y) {
    if (phone->landscape) {
        *x = (0.5f - v) * phone->content_height;
        *y = (u - 0.5f) * phone->content_width;
    } else {
        *x = (u - 0.5f) * phone->content_width;
        *y = (v - 0.5f) * phone->content_height;
    }
}

// content coordinates to coordinates in the video frame
static void
content_to_frame(enum sc_orientation orientation, float u, float v, float *s,
                 float *t) {
    switch (orientation) {
        case SC_ORIENTATION_0:
            *s = u;
            *t = v;
            break;
        case SC_ORIENTATION_90:
            *s = v;
            *t = 1 - u;
            break;
        case SC_ORIENTATION_180:
            *s = 1 - u;
            *t = 1 - v;
            break;
        case SC_ORIENTATION_270:
            *s = 1 - v;
            *t = u;
            break;
        case SC_ORIENTATION_FLIP_0:
            *s = 1 - u;
            *t = v;
            break;
        case SC_ORIENTATION_FLIP_90:
            *s = 1 - v;
            *t = 1 - u;
            break;
        case SC_ORIENTATION_FLIP_180:
            *s = u;
            *t = 1 - v;
            break;
        default:
            assert(orientation == SC_ORIENTATION_FLIP_270);
            *s = v;
            *t = u;
            break;
    }
}

struct screen_mesh {
    SDL_FPoint position[SCREEN_ROWS][SCREEN_COLUMNS + 1];
    float u[SCREEN_ROWS][SCREEN_COLUMNS + 1];
    float v[SCREEN_ROWS][SCREEN_COLUMNS + 1];
};

// The screen is split into small cells, so that the affine texture mapping of
// each triangle approximates the perspective
static void
get_screen_mesh(const struct camera *camera, const struct sc_phone3d *phone,
                float max_half_width, float max_half_height,
                struct screen_mesh *mesh) {
    float hh = camera->model->display_height / 2;
    float r = camera->model->display_radius;

    for (int row = 0; row < SCREEN_ROWS; ++row) {
        float y;
        int from_bottom = SCREEN_ROWS - 1 - row;
        if (row <= CORNER_STEPS || from_bottom <= CORNER_STEPS) {
            int step = row <= CORNER_STEPS ? row : from_bottom;
            float angle = PI / 2 * step / CORNER_STEPS;
            y = hh - r + r * cosf(angle);
            if (row <= CORNER_STEPS) {
                y = -y;
            }
        } else {
            float t = (float) (row - CORNER_STEPS)
                    / (SCREEN_ROWS - 1 - 2 * CORNER_STEPS);
            y = (hh - r) * (2 * t - 1);
        }

        y = fminf(max_half_height, fmaxf(-max_half_height, y));
        float half_width = fminf(max_half_width,
                                 get_display_half_width(camera->model, y));

        for (int column = 0; column <= SCREEN_COLUMNS; ++column) {
            float x = half_width * (2.f * column / SCREEN_COLUMNS - 1);
            struct vec3 p = vec3(x, y, camera->model->depth / 2);
            mesh->position[row][column] = project(camera, p);
            model_to_content(phone, x, y, &mesh->u[row][column],
                             &mesh->v[row][column]);
        }
    }
}

static inline SDL_Vertex
screen_vertex(const struct screen_mesh *mesh, int row, int column,
              SDL_FColor color) {
    SDL_FPoint p = mesh->position[row][column];
    return vertex(p.x, p.y, color);
}

static void
draw_screen_video(struct batch *batch, const struct screen_mesh *mesh,
                  SDL_Texture *texture, const struct sc_size *frame_size,
                  enum sc_orientation orientation) {
    float scale_s = 1;
    float scale_t = 1;
    if (texture) {
        float w, h;
        if (SDL_GetTextureSize(texture, &w, &h) && w > 0 && h > 0) {
            // the texture may be larger than the video frame
            scale_s = frame_size->width / w;
            scale_t = frame_size->height / h;
        }
    }

    SDL_FColor color = {1, 1, 1, 1};
    if (!texture) {
        color.r = color.g = color.b = 0;
    }

    batch_set_texture(batch, texture);
    for (int row = 0; row + 1 < SCREEN_ROWS; ++row) {
        for (int column = 0; column < SCREEN_COLUMNS; ++column) {
            int rows[] = {row, row, row + 1, row + 1};
            int columns[] = {column, column + 1, column + 1, column};
            SDL_Vertex v[4];
            for (int i = 0; i < 4; ++i) {
                v[i] = screen_vertex(mesh, rows[i], columns[i], color);
                float s, t;
                content_to_frame(orientation, mesh->u[rows[i]][columns[i]],
                                 mesh->v[rows[i]][columns[i]], &s, &t);
                v[i].tex_coord.x = fminf(1, fmaxf(0, s)) * scale_s;
                v[i].tex_coord.y = fminf(1, fmaxf(0, t)) * scale_t;
            }
            batch_quad(batch, v[0], v[1], v[2], v[3]);
        }
    }
    batch_set_texture(batch, NULL);
}

static void
draw_screen_icon(struct batch *batch, const struct camera *camera,
                 const struct sc_phone3d *phone, SDL_Texture *texture) {
    float w, h;
    if (!SDL_GetTextureSize(texture, &w, &h) || w <= 0 || h <= 0) {
        return;
    }

    // half of the screen width, keeping the icon aspect ratio
    float half_w = camera->model->display_width / 4;
    float front = camera->model->depth / 2;
    float half_h = half_w * h / w;

    SDL_FColor white = {1, 1, 1, 1};
    batch_set_texture(batch, texture);
    #define ICON_STEPS 8
    for (int i = 0; i < ICON_STEPS * ICON_STEPS; ++i) {
        int cx = i % ICON_STEPS;
        int cy = i / ICON_STEPS;
        int dx[] = {0, 1, 1, 0};
        int dy[] = {0, 0, 1, 1};
        SDL_Vertex v[4];
        for (int k = 0; k < 4; ++k) {
            float s = (float) (cx + dx[k]) / ICON_STEPS;
            float t = (float) (cy + dy[k]) / ICON_STEPS;
            // the icon stays upright in landscape
            float x = half_w * (2 * s - 1);
            float y = half_h * (2 * t - 1);
            struct vec3 p = phone->landscape ? vec3(-y, x, front)
                                             : vec3(x, y, front);
            SDL_FPoint sp = project(camera, p);
            v[k] = vertex(sp.x, sp.y, white);
            v[k].tex_coord.x = s;
            v[k].tex_coord.y = t;
        }
        batch_quad(batch, v[0], v[1], v[2], v[3]);
    }
    batch_set_texture(batch, NULL);
}

// smooth the edge of the screen and add a reflection on the glass
static void
draw_screen_edge(struct batch *batch, const struct screen_mesh *mesh) {
    SDL_FColor edge = {GLASS.r, GLASS.g, GLASS.b, 1};
    SDL_FColor clear = {GLASS.r, GLASS.g, GLASS.b, 0};

    // the outline: top row, right column, bottom row, left column
    SDL_FPoint outline[2 * (SCREEN_ROWS + SCREEN_COLUMNS)];
    int count = 0;
    for (int i = 0; i < SCREEN_COLUMNS; ++i) {
        outline[count++] = mesh->position[0][i];
    }
    for (int i = 0; i < SCREEN_ROWS - 1; ++i) {
        outline[count++] = mesh->position[i][SCREEN_COLUMNS];
    }
    for (int i = SCREEN_COLUMNS; i > 0; --i) {
        outline[count++] = mesh->position[SCREEN_ROWS - 1][i];
    }
    for (int i = SCREEN_ROWS - 1; i > 0; --i) {
        outline[count++] = mesh->position[i][0];
    }

    SDL_FPoint center =
        mesh->position[SCREEN_ROWS / 2][SCREEN_COLUMNS / 2];
    for (int i = 0; i < count; ++i) {
        SDL_FPoint a = outline[i];
        SDL_FPoint b = outline[(i + 1) % count];
        // move inwards by one pixel
        float al = fmaxf(1, hypotf(center.x - a.x, center.y - a.y));
        float bl = fmaxf(1, hypotf(center.x - b.x, center.y - b.y));
        batch_quad(batch,
                   vertex(a.x, a.y, edge),
                   vertex(b.x, b.y, edge),
                   vertex(b.x + (center.x - b.x) / bl,
                          b.y + (center.y - b.y) / bl, clear),
                   vertex(a.x + (center.x - a.x) / al,
                          a.y + (center.y - a.y) / al, clear));
    }

}

static void
draw_screen_glare(struct batch *batch, const struct screen_mesh *mesh,
                  const struct sc_phone3d *phone) {
    // no reflection when facing the screen, to keep the content readable
    float tilt = 1 - cosf(phone->yaw) * cosf(phone->pitch);
    float strength = fminf(0.09f, 0.4f * tilt);
    if (strength <= 0.001f) {
        return;
    }

    float band = 0.9f + 1.6f * phone->yaw + 1.2f * phone->pitch;
    batch_set_texture(batch, phone->screen_reflection);
    for (int row = 0; row + 1 < SCREEN_ROWS; ++row) {
        for (int column = 0; column < SCREEN_COLUMNS; ++column) {
            int rows[] = {row, row, row + 1, row + 1};
            int columns[] = {column, column + 1, column + 1, column};
            SDL_Vertex v[4];
            for (int i = 0; i < 4; ++i) {
                float u = mesh->u[rows[i]][columns[i]];
                float w = mesh->v[rows[i]][columns[i]];
                SDL_FColor color = {1, 1, 1, strength};
                v[i] = screen_vertex(mesh, rows[i], columns[i], color);
                v[i].tex_coord.x = 0.5f + (u + w - band)
                                        / SC_PHONE3D_SCREEN_REFLECTION_RANGE;
                v[i].tex_coord.y = 0.5f;
            }
            batch_quad(batch, v[0], v[1], v[2], v[3]);
        }
    }
    batch_set_texture(batch, NULL);
}

void
sc_phone3d_init(struct sc_phone3d *phone) {
    phone->model = &sc_phone3d_models[0];
    phone->color = 0;
    sc_phone3d_model_paint(&phone->painted, phone->model, 0);
    phone->front_camera = true;
    phone->side_width = 0;
    phone->overlay = NULL;
    phone->overlay_userdata = NULL;
    phone->flash_light = 0;
    phone->yaw = 0;
    phone->pitch = 0;
    phone->roll = 0;
    phone->local_pitch = false;
    phone->render_margin = 0;
    phone->drag = SC_PHONE3D_DRAG_NONE;
    phone->pressed = SC_PHONE3D_OUTSIDE;
    phone->move_x = 0;
    phone->move_y = 0;
    phone->moved = false;
    phone->back_texture = NULL;
    phone->camera_plate_texture = NULL;
    phone->flash_texture = NULL;
    phone->flash_light_texture = NULL;
    phone->back_reflection = NULL;
    phone->screen_reflection = NULL;
    phone->canvas = NULL;
    phone->skin_image = NULL;
    phone->skin_texture = NULL;

    struct sc_size size = {1080, 2400};
    sc_phone3d_layout(phone, size, size);
}

void
sc_phone3d_set_model(struct sc_phone3d *phone,
                     const struct sc_phone3d_model *model) {
    phone->model = model;
    phone->color = 0;
    sc_phone3d_model_paint(&phone->painted, model, 0);
    phone->pressed = SC_PHONE3D_OUTSIDE;
    // created again for this model on the next rendering
    SDL_DestroyTexture(phone->back_texture);
    SDL_DestroyTexture(phone->camera_plate_texture);
    SDL_DestroyTexture(phone->flash_texture);
    SDL_DestroyTexture(phone->back_reflection);
    SDL_DestroyTexture(phone->screen_reflection);
    phone->back_texture = NULL;
    phone->camera_plate_texture = NULL;
    phone->flash_texture = NULL;
    phone->back_reflection = NULL;
    phone->screen_reflection = NULL;
}

void
sc_phone3d_set_color(struct sc_phone3d *phone, int color) {
    phone->color = color;
    sc_phone3d_model_paint(&phone->painted, phone->model, color);
    // painted again on the next rendering
    SDL_DestroyTexture(phone->back_texture);
    SDL_DestroyTexture(phone->camera_plate_texture);
    SDL_DestroyTexture(phone->flash_texture);
    SDL_DestroyTexture(phone->back_reflection);
    SDL_DestroyTexture(phone->screen_reflection);
    phone->back_texture = NULL;
    phone->camera_plate_texture = NULL;
    phone->flash_texture = NULL;
    phone->back_reflection = NULL;
    phone->screen_reflection = NULL;
}

void
sc_phone3d_set_skin(struct sc_phone3d *phone, SDL_Surface *image) {
    assert(!image || image->format == SDL_PIXELFORMAT_RGBA32);

    // the fine grain of the laminate
    for (int y = 0; image && y < image->h; ++y) {
        uint8_t *row = (uint8_t *) image->pixels + y * image->pitch;
        for (int x = 0; x < image->w; ++x) {
            uint32_t h = x * 374761393u + y * 668265263u;
            h = (h ^ (h >> 13)) * 1274126177u;
            int grain = (int) ((h ^ (h >> 16)) % 7) - 3;
            for (int i = 0; i < 3; ++i) {
                int value = row[4 * x + i] + grain;
                row[4 * x + i] = value < 0 ? 0 : value > 255 ? 255 : value;
            }
        }
    }

    SDL_DestroySurface(phone->skin_image);
    SDL_DestroyTexture(phone->skin_texture);
    phone->skin_image = image;
    phone->skin_texture = NULL;
}

void
sc_phone3d_destroy(struct sc_phone3d *phone) {
    SDL_DestroySurface(phone->skin_image);
    SDL_DestroyTexture(phone->skin_texture);
    phone->skin_image = NULL;
    phone->skin_texture = NULL;
    SDL_DestroyTexture(phone->back_texture);
    SDL_DestroyTexture(phone->camera_plate_texture);
    SDL_DestroyTexture(phone->flash_texture);
    SDL_DestroyTexture(phone->flash_light_texture);
    SDL_DestroyTexture(phone->canvas);
    SDL_DestroyTexture(phone->back_reflection);
    SDL_DestroyTexture(phone->screen_reflection);
    phone->back_reflection = NULL;
    phone->screen_reflection = NULL;
    phone->back_texture = NULL;
    phone->camera_plate_texture = NULL;
    phone->flash_texture = NULL;
    phone->flash_light_texture = NULL;
    phone->canvas = NULL;
}

// millimeters per content pixel, for the content to fit in the display
static float
get_content_scale(const struct sc_phone3d_model *model,
                  struct sc_size content_size) {
    float short_side = MIN(content_size.width, content_size.height);
    float long_side = MAX(content_size.width, content_size.height);
    return fminf(model->display_width / short_side,
                 model->display_height / long_side);
}

void
sc_phone3d_get_frame_size(const struct sc_phone3d *phone, bool landscape,
                          float *width, float *height) {
    float w = 2 * phone->model->half_width + MARGIN_X;
    float h = 2 * phone->model->half_height + MARGIN_Y;
    if (landscape) {
        float tmp = w;
        w = h;
        h = tmp;
    }
    *width = w + phone->side_width;
    *height = h;
}

struct sc_size
sc_phone3d_get_footprint(const struct sc_phone3d *phone,
                         struct sc_size content_size) {
    if (!content_size.width || !content_size.height) {
        return content_size;
    }

    float scale = get_content_scale(phone->model, content_size);
    float width;
    float height;
    sc_phone3d_get_frame_size(phone, content_size.width > content_size.height,
                              &width, &height);

    struct sc_size result = {
        .width = MIN(width / scale + 0.5f, 0xFFFF),
        .height = MIN(height / scale + 0.5f, 0xFFFF),
    };
    return result;
}

void
sc_phone3d_layout(struct sc_phone3d *phone, struct sc_size viewport,
                  struct sc_size content_size) {
    if (!content_size.width || !content_size.height) {
        return;
    }

    float content_scale = get_content_scale(phone->model, content_size);
    phone->content_width = content_size.width * content_scale;
    phone->content_height = content_size.height * content_scale;
    phone->landscape = content_size.width > content_size.height;

    // fill the display if the proportions are almost the same, otherwise thin
    // black bars would cut its round corners
    float display_width = phone->landscape ? phone->model->display_height
                                           : phone->model->display_width;
    float display_height = phone->landscape ? phone->model->display_width
                                            : phone->model->display_height;
    if (phone->content_width > display_width * (1 - MAX_CONTENT_STRETCH)
            && phone->content_height
                    > display_height * (1 - MAX_CONTENT_STRETCH)) {
        phone->content_width = display_width;
        phone->content_height = display_height;
    }

    float width;
    float height;
    sc_phone3d_get_frame_size(phone, phone->landscape, &width, &height);

    float scale = fminf(viewport.width / width, viewport.height / height);
    // the screen is at its exact size when facing the viewer
    phone->focal = scale * (CAMERA_DISTANCE - phone->painted.depth / 2);
    // the reserved side is on the right of the phone
    phone->center_x = (viewport.width - scale * phone->side_width) / 2.f;
    phone->center_y = viewport.height / 2.f;
}

void
sc_phone3d_rotate(struct sc_phone3d *phone, float dx, float dy) {
    phone->yaw = remainderf(phone->yaw + dx * ROTATION_SPEED, 2 * PI);
    float pitch = phone->pitch + dy * ROTATION_SPEED;
    phone->pitch = fminf(PI / 2, fmaxf(-PI / 2, pitch));
}

void
sc_phone3d_snap(struct sc_phone3d *phone) {
    if (fabsf(phone->yaw) < SNAP_ANGLE && fabsf(phone->pitch) < SNAP_ANGLE) {
        sc_phone3d_reset_view(phone);
    }
}

void
sc_phone3d_reset_view(struct sc_phone3d *phone) {
    phone->yaw = 0;
    phone->pitch = 0;
}

static bool
is_in_hull(const struct point *hull, int count, float x, float y) {
    struct point p = {x, y, {0, 0, 0, 0}};
    for (int i = 0; i < count; ++i) {
        if (turn(&hull[i], &hull[(i + 1) % count], &p) < 0) {
            return false;
        }
    }
    return count > 2;
}

static bool
is_in_slab(const struct camera *camera, const struct slab *slab, float x,
           float y) {
    struct point hull[HULL_CAPACITY + 1];
    int count = get_slab_hull(camera, slab, false, hull);
    return is_in_hull(hull, count, x, y);
}

bool
sc_phone3d_unproject(const struct sc_phone3d *phone, float x, float y,
                     float *u, float *v) {
    struct camera camera = get_camera(phone);

    // cast a ray from the eye through the point, in model coordinates
    struct vec3 direction = vec3((x - camera.center_x) / camera.focal,
                                 (y - camera.center_y) / camera.focal, -1);
    struct vec3 eye = to_model(&camera, camera.eye);
    struct vec3 ray = to_model(&camera, direction);

    *u = -1;
    *v = -1;
    float front = phone->painted.depth / 2;
    if (eye.z <= front || ray.z >= 0) {
        return false;
    }

    float t = (front - eye.z) / ray.z;
    model_to_content(phone, eye.x + t * ray.x, eye.y + t * ray.y, u, v);
    return true;
}

void
sc_phone3d_project(const struct sc_phone3d *phone, float u, float v,
                   float *x, float *y) {
    struct camera camera = get_camera(phone);
    float mx, my;
    content_to_model(phone, u, v, &mx, &my);
    SDL_FPoint p = project(&camera, vec3(mx, my, phone->painted.depth / 2));
    *x = p.x;
    *y = p.y;
}

enum sc_phone3d_part
sc_phone3d_hit(const struct sc_phone3d *phone, float x, float y) {
    float u, v;
    if (sc_phone3d_unproject(phone, x, y, &u, &v)) {
        float mx, my;
        content_to_model(phone, u, v, &mx, &my);
        if (is_in_screen(phone, mx, my)) {
            return SC_PHONE3D_SCREEN;
        }
    }

    struct camera camera = get_camera(phone);
    struct slab body = get_body(&phone->painted);
    bool in_body = is_in_slab(&camera, &body, x, y);

    struct button_area areas[MAX_AREAS];
    int count = get_button_areas(phone->model, areas);
    for (int i = 0; i < count; ++i) {
        // a button behind the body can only be hit where it sticks out
        if ((is_side_visible(&camera, areas[i].side) || !in_body)
                && is_in_slab(&camera, &areas[i].slab, x, y)) {
            return areas[i].part;
        }
    }

    if (in_body) {
        return SC_PHONE3D_BODY;
    }

    if (phone->model->style == SC_PHONE3D_STYLE_GALAXY) {
        struct slab island = get_camera_island(phone->model);
        if (is_in_slab(&camera, &island, x, y)) {
            return SC_PHONE3D_BODY;
        }
    }

    const struct sc_phone3d_disc *disc =
        sc_phone3d_backs_get_disc(phone->model);
    if (disc) {
        struct slab cameras =
            get_back_part(phone->model, disc->left, disc->top, 0, disc->radius,
                          disc->radius, disc->radius, phone->model->protrusion,
                          0.1f, &phone->model->ring);
        if (is_in_slab(&camera, &cameras, x, y)) {
            return SC_PHONE3D_BODY;
        }
    }
    return SC_PHONE3D_OUTSIDE;
}

static void
draw_phone(struct sc_phone3d *phone, SDL_Renderer *renderer,
           SDL_Texture *texture, const struct sc_size *frame_size,
           enum sc_orientation orientation) {
    if (!phone->back_texture) {
        phone->back_texture =
            sc_phone3d_skin_create_back(renderer, &phone->painted);
        phone->camera_plate_texture =
            sc_phone3d_skin_create_camera_plate(renderer, &phone->painted);
        phone->flash_texture =
            sc_phone3d_skin_create_flash(renderer, &phone->painted);
        phone->back_reflection =
            sc_phone3d_skin_create_reflection(renderer, false);
        phone->screen_reflection =
            sc_phone3d_skin_create_reflection(renderer, true);
    }

    if (phone->flash_light && !phone->flash_light_texture) {
        phone->flash_light_texture =
            sc_phone3d_skin_create_flash_light(renderer);
    }

    if (phone->skin_image && !phone->skin_texture) {
        phone->skin_texture =
            SDL_CreateTextureFromSurface(renderer, phone->skin_image);
        if (!phone->skin_texture) {
            LOGE("Could not create the skin texture: %s", SDL_GetError());
        }
    }

    const struct sc_phone3d_model *model = &phone->painted;
    struct camera camera = get_camera(phone);
    struct slab body = get_body(model);
    float front = model->depth / 2;
    bool back_visible =
        is_facing(&camera, vec3(0, 0, -front), vec3(0, 0, -1));
    bool right_visible = is_side_visible(&camera, 1);
    bool left_visible = is_side_visible(&camera, -1);
    bool bottom_visible =
        is_facing(&camera, vec3(0, model->half_height, 0), vec3(0, 1, 0));

    struct batch batch;
    batch.renderer = renderer;
    batch.texture = NULL;
    batch.count = 0;
    batch.overlay_count = 0;

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

    draw_shadow(&batch, &camera, &body);

    // what is behind the body
    if (!back_visible) {
        draw_back(&batch, &camera, phone, false);
    }
    if (!right_visible) {
        draw_keys(&batch, &camera, phone, 1);
    }
    if (!left_visible) {
        draw_keys(&batch, &camera, phone, -1);
    }
    if (model->s_pen && !bottom_visible) {
        draw_s_pen(&batch, &camera);
    }

    draw_slab(&batch, &camera, &body);
    draw_body_details(&batch, &camera);

    if (is_facing(&camera, vec3(0, 0, front), vec3(0, 0, 1))) {
        // the display is off around the content
        struct screen_mesh display;
        get_screen_mesh(&camera, phone, model->display_width,
                        model->display_height, &display);
        draw_screen_video(&batch, &display, NULL, NULL, orientation);

        if (texture && !frame_size) {
            draw_screen_icon(&batch, &camera, phone, texture);
        } else if (texture) {
            float half_width = phone->content_width / 2;
            float half_height = phone->content_height / 2;
            struct screen_mesh content;
            get_screen_mesh(&camera, phone,
                            phone->landscape ? half_height : half_width,
                            phone->landscape ? half_width : half_height,
                            &content);
            draw_screen_video(&batch, &content, texture, frame_size,
                              orientation);
            draw_screen_edge(&batch, &content);
        }
        draw_screen_glare(&batch, &display, phone);
        if (phone->front_camera) {
            draw_front_camera(&batch, &camera);
        }
    }

    // what is in front of the body
    if (back_visible) {
        draw_back(&batch, &camera, phone, true);
    }
    if (right_visible) {
        draw_keys(&batch, &camera, phone, 1);
    }
    if (left_visible) {
        draw_keys(&batch, &camera, phone, -1);
    }
    if (model->s_pen && bottom_visible) {
        draw_s_pen(&batch, &camera);
    }

    batch_flush(&batch);

    if (phone->overlay) {
        phone->overlay(phone->overlay_userdata, renderer);
    }

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

// a transparent texture, SUPERSAMPLING times larger than the output
static SDL_Texture *
get_canvas(struct sc_phone3d *phone, SDL_Renderer *renderer) {
    int w;
    int h;
    if (!SDL_GetCurrentRenderOutputSize(renderer, &w, &h)) {
        return NULL;
    }
    w *= SUPERSAMPLING;
    h *= SUPERSAMPLING;

    SDL_Texture *canvas = phone->canvas;
    if (canvas && canvas->w == w && canvas->h == h) {
        return canvas;
    }

    SDL_DestroyTexture(canvas);
    canvas = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                               SDL_TEXTUREACCESS_TARGET, w, h);
    if (canvas
            && (!SDL_SetTextureBlendMode(canvas,
                                         SDL_BLENDMODE_BLEND_PREMULTIPLIED)
                || !SDL_SetTextureScaleMode(canvas, SDL_SCALEMODE_LINEAR))) {
        SDL_DestroyTexture(canvas);
        canvas = NULL;
    }
    phone->canvas = canvas;
    return canvas;
}

void
sc_phone3d_render(struct sc_phone3d *phone, SDL_Renderer *renderer,
                  SDL_Texture *texture, const struct sc_size *frame_size,
                  enum sc_orientation orientation) {
    SDL_Texture *target = SDL_GetRenderTarget(renderer);
    SDL_Texture *canvas = get_canvas(phone, renderer);
    if (!canvas || !SDL_SetRenderTarget(renderer, canvas)) {
        LOGW("Could not smooth the edges: %s", SDL_GetError());
        draw_phone(phone, renderer, texture, frame_size, orientation);
        return;
    }

    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
    SDL_RenderClear(renderer);
    SDL_SetRenderScale(renderer, SUPERSAMPLING, SUPERSAMPLING);
    draw_phone(phone, renderer, texture, frame_size, orientation);
    SDL_SetRenderScale(renderer, 1, 1);

    SDL_SetRenderTarget(renderer, target);
    SDL_RenderTexture(renderer, canvas, NULL, NULL);
}
