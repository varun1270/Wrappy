#include "showcase.h"

#include <math.h>

#include "util/log.h"

#define PI 3.14159265f

// the part of the video covered by the phone and its margins
#define PHONE_SCALE 0.90f

#define SWAY_PERIOD 7000.f // in milliseconds
#define SPIN_PERIOD 9000.f

#define TOUCH_RADIUS 4.2f // in millimeters
#define TOUCH_FADE 420.f // in milliseconds

const char *const sc_showcase_shape_names[SC_SHOWCASE_SHAPE_COUNT] = {
    [SC_SHOWCASE_SHAPE_TALL] = "9:16",
    [SC_SHOWCASE_SHAPE_SQUARE] = "1:1",
    [SC_SHOWCASE_SHAPE_WIDE] = "16:9",
};

const char *const sc_showcase_motion_names[SC_SHOWCASE_MOTION_COUNT] = {
    [SC_SHOWCASE_MOTION_STILL] = "Still",
    [SC_SHOWCASE_MOTION_SWAY] = "Sway",
    [SC_SHOWCASE_MOTION_SPIN] = "Spin",
};

const struct sc_showcase_background
sc_showcase_backgrounds[SC_SHOWCASE_BACKGROUND_COUNT] = {
    {"midnight", "Midnight", {0.13f, 0.11f, 0.29f}, {0.02f, 0.02f, 0.06f},
     {0.45f, 0.33f, 0.98f, 0.42f}},
    {"sunset", "Sunset", {0.99f, 0.58f, 0.38f}, {0.60f, 0.16f, 0.46f},
     {1, 0.84f, 0.55f, 0.45f}},
    {"ocean", "Ocean", {0.12f, 0.58f, 0.86f}, {0.03f, 0.13f, 0.38f},
     {0.40f, 0.95f, 0.95f, 0.32f}},
    {"paper", "Paper", {0.97f, 0.97f, 0.98f}, {0.80f, 0.83f, 0.89f},
     {1, 1, 1, 0.70f}},
    {"graphite", "Graphite", {0.27f, 0.28f, 0.31f}, {0.07f, 0.07f, 0.08f},
     {0.75f, 0.78f, 0.85f, 0.20f}},
    // a flat color, to be replaced in a video editor
    {"green", "Green screen", {0, 0.69f, 0.25f}, {0, 0.69f, 0.25f},
     {0, 0, 0, 0}},
    {"image", "Choose image", {0.35f, 0.35f, 0.39f},
     {0.18f, 0.18f, 0.22f}, {0, 0, 0, 0}},
};

struct sc_size
sc_showcase_get_size(enum sc_showcase_shape shape) {
    struct sc_size size = {1080, 1080};
    if (shape == SC_SHOWCASE_SHAPE_TALL) {
        size.height = 1920;
    } else if (shape == SC_SHOWCASE_SHAPE_WIDE) {
        size.width = 1920;
    }
    return size;
}

void
sc_showcase_get_motion(enum sc_showcase_motion motion, uint64_t elapsed_ms,
                       float *yaw, float *pitch) {
    *yaw = 0;
    *pitch = 0;
    if (motion == SC_SHOWCASE_MOTION_SWAY) {
        float t = 2 * PI * fmodf(elapsed_ms, 2 * SWAY_PERIOD) / SWAY_PERIOD;
        *yaw = 0.38f * sinf(t);
        // at half the speed, not to repeat the same move
        *pitch = 0.07f * sinf(t / 2);
    } else if (motion == SC_SHOWCASE_MOTION_SPIN) {
        float t = fmodf(elapsed_ms, SPIN_PERIOD) / SPIN_PERIOD;
        // slower when it shows the front or the back
        *yaw = 2 * PI * t - 0.35f * sinf(4 * PI * t);
    }
}

void
sc_showcase_init(struct sc_showcase *showcase) {
    showcase->target = NULL;
    showcase->canvas = NULL;
}

void
sc_showcase_destroy(struct sc_showcase *showcase) {
    // NULL is accepted
    SDL_DestroyTexture(showcase->target);
    SDL_DestroyTexture(showcase->canvas);
    sc_showcase_init(showcase);
}

#define DISC_SEGMENTS 64
#define DISC_RINGS 12

// A disc, whose opacity is given at DISC_RINGS + 1 distances from its center
static void
draw_disc(SDL_Renderer *renderer, float x, float y, float radius,
          const float color[3], const float *alphas) {
    SDL_Vertex vertices[(DISC_RINGS + 1) * DISC_SEGMENTS];
    int indices[DISC_RINGS * DISC_SEGMENTS * 6];
    float xs[DISC_SEGMENTS];
    float ys[DISC_SEGMENTS];
    for (int i = 0; i < DISC_SEGMENTS; ++i) {
        float a = 2 * PI * i / DISC_SEGMENTS;
        xs[i] = cosf(a);
        ys[i] = sinf(a);
    }
    int n = 0;
    for (int ring = 0; ring <= DISC_RINGS; ++ring) {
        float r = radius * ring / DISC_RINGS;
        for (int i = 0; i < DISC_SEGMENTS; ++i) {
            SDL_Vertex v = {
                .position = {x + r * xs[i], y + r * ys[i]},
                .color = {color[0], color[1], color[2], alphas[ring]},
            };
            int index = ring * DISC_SEGMENTS + i;
            vertices[index] = v;
            if (ring) {
                int next = ring * DISC_SEGMENTS + (i + 1) % DISC_SEGMENTS;
                indices[n++] = index;
                indices[n++] = next;
                indices[n++] = index - DISC_SEGMENTS;
                indices[n++] = next;
                indices[n++] = next - DISC_SEGMENTS;
                indices[n++] = index - DISC_SEGMENTS;
            }
        }
    }
    if (!SDL_RenderGeometry(renderer, NULL, vertices, ARRAY_LEN(vertices),
                            indices, n)) {
        LOGE("Could not render geometry: %s", SDL_GetError());
    }
}

static void
draw_background(SDL_Renderer *renderer, struct sc_size size,
                const struct sc_showcase_background *background) {
    SDL_Vertex vertices[4];
    for (int i = 0; i < 4; ++i) {
        int right = i & 1;
        int bottom = i >> 1;
        // the two other corners are halfway
        float t = (right + bottom) / 2.f;
        const float *a = background->top;
        const float *b = background->bottom;
        SDL_Vertex v = {
            .position = {right * size.width, bottom * size.height},
            .color = {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t,
                      a[2] + (b[2] - a[2]) * t, 1},
        };
        vertices[i] = v;
    }
    static const int indices[] = {0, 1, 2, 1, 3, 2};
    if (!SDL_RenderGeometry(renderer, NULL, vertices, 4, indices, 6)) {
        LOGE("Could not render geometry: %s", SDL_GetError());
    }

    if (background->glow[3]) {
        float alphas[DISC_RINGS + 1];
        for (int i = 0; i <= DISC_RINGS; ++i) {
            float t = (float) i / DISC_RINGS;
            alphas[i] = background->glow[3] * (1 - t * t) * (1 - t * t);
        }
        draw_disc(renderer, size.width * 0.5f, size.height * 0.42f,
                  0.62f * MAX(size.width, size.height), background->glow,
                  alphas);
    }
}

// a disc under the finger, and a ring growing when it is lifted
static void
draw_touch(SDL_Renderer *renderer, const struct sc_phone3d *phone,
           const struct sc_showcase_touch *touch, uint64_t now) {
    if (!touch->down_at || cosf(phone->yaw) * cosf(phone->pitch) <= 0) {
        return; // never touched, or the screen is not visible
    }
    float age = touch->down ? 0 : (float) (now - touch->up_at) / TOUCH_FADE;
    if (age >= 1) {
        return;
    }

    float x, y;
    sc_phone3d_project(phone, touch->u, touch->v, &x, &y);
    // pixels per millimeter, along the height which is not affected by the yaw
    float x1, y1;
    sc_phone3d_project(phone, touch->u, touch->v + 0.01f, &x1, &y1);
    float unit = hypotf(x1 - x, y1 - y) / (0.01f * phone->content_height);

    float alphas[DISC_RINGS + 1];
    for (int i = 0; i <= DISC_RINGS; ++i) {
        float t = (float) i / DISC_RINGS;
        float edge = fminf(1, (1 - t) * DISC_RINGS / 1.5f);
        // more opaque on its border
        alphas[i] = (0.30f + 0.45f * powf(t, 6)) * edge * (1 - age);
    }
    float grow = 1 - (1 - age) * (1 - age);
    float radius = TOUCH_RADIUS * unit * (1 + 0.9f * grow);

    static const float shade[] = {0, 0, 0};
    float shadow[DISC_RINGS + 1];
    for (int i = 0; i <= DISC_RINGS; ++i) {
        // to be visible on white too
        shadow[i] = 0.5f * alphas[i];
    }
    draw_disc(renderer, x, y, 1.18f * radius, shade, shadow);
    static const float white[] = {1, 1, 1};
    draw_disc(renderer, x, y, radius, white, alphas);
}

static bool
prepare_target(struct sc_showcase *showcase, SDL_Renderer *renderer,
               struct sc_size size) {
    SDL_Texture *target = showcase->target;
    if (target && target->w == size.width && target->h == size.height) {
        return true;
    }
    SDL_DestroyTexture(target);
    showcase->target = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                         SDL_TEXTUREACCESS_TARGET, size.width,
                                         size.height);
    return showcase->target;
}

bool
sc_showcase_render(struct sc_showcase *showcase, SDL_Renderer *renderer,
                   struct sc_size size, const struct sc_showcase_config *config,
                   const struct sc_showcase_touch *touch, uint64_t now,
                   uint64_t elapsed, struct sc_phone3d *phone,
                   struct sc_size content_size, SDL_Texture *texture,
                   const struct sc_size *frame_size,
                   enum sc_orientation orientation, SDL_Texture *background) {
    SDL_Texture *previous = SDL_GetRenderTarget(renderer);
    if (!prepare_target(showcase, renderer, size)
            || !SDL_SetRenderTarget(renderer, showcase->target)) {
        LOGW("Could not render the showcase: %s", SDL_GetError());
        return false;
    }

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    if (config->background == SC_SHOWCASE_BACKGROUND_IMAGE && background) {
        // Fill the canvas while preserving the image's aspect ratio.
        float scale = fmaxf((float) size.width / background->w,
                            (float) size.height / background->h);
        SDL_FRect dst = {(size.width - background->w * scale) / 2,
                         (size.height - background->h * scale) / 2,
                         background->w * scale, background->h * scale};
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        SDL_RenderTexture(renderer, background, NULL, &dst);
    } else {
        draw_background(renderer, size,
                        &sc_showcase_backgrounds[config->background]);
    }

    // the same phone, seen by another camera, without the interface
    struct sc_phone3d view = *phone;
    view.canvas = showcase->canvas;
    view.overlay = NULL;
    view.side_width = 0;
    float yaw, pitch;
    sc_showcase_get_motion(config->motion, elapsed, &yaw, &pitch);
    view.yaw = remainderf(view.yaw + yaw, 2 * PI);
    view.pitch += pitch;
    sc_phone3d_layout(&view, size, content_size);
    view.focal *= PHONE_SCALE;
    sc_phone3d_render(&view, renderer, texture, frame_size, orientation);

    // the textures are created on first rendering
    showcase->canvas = view.canvas;
    phone->back_texture = view.back_texture;
    phone->camera_plate_texture = view.camera_plate_texture;
    phone->flash_texture = view.flash_texture;
    phone->back_reflection = view.back_reflection;
    phone->screen_reflection = view.screen_reflection;
    phone->skin_texture = view.skin_texture;

    if (config->taps) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        draw_touch(renderer, &view, touch, now);
    }
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

    SDL_SetRenderTarget(renderer, previous);
    return true;
}
