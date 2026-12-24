#include "phone3d_skin.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>

#include "util/log.h"

#define BACK_PIXELS_PER_MM 10
#define LENS_SIZE 192
#define FLASH_SIZE 64
#define REFLECTION_SIZE 1024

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

static void
put_pixel(uint8_t *pixel, struct rgb color, float alpha) {
    pixel[0] = clamp01(color.r / 255) * 255 + 0.5f;
    pixel[1] = clamp01(color.g / 255) * 255 + 0.5f;
    pixel[2] = clamp01(color.b / 255) * 255 + 0.5f;
    pixel[3] = clamp01(alpha) * 255 + 0.5f;
}

static SDL_Texture *
create_texture(SDL_Renderer *renderer, const uint8_t *pixels, int w, int h) {
    SDL_Texture *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                                             SDL_TEXTUREACCESS_STATIC, w, h);
    if (!texture
            || !SDL_UpdateTexture(texture, NULL, pixels, w * 4)
            || !SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND)
            || !SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR)) {
        LOGE("Could not create phone texture: %s", SDL_GetError());
        SDL_DestroyTexture(texture);
        return NULL;
    }
    return texture;
}

// the color of the back, from the top (t = 0) to the bottom (t = 1)
static struct rgb
get_back_gradient(const struct sc_phone3d_model *model, float t) {
    static const float stops[] = {0, 0.18f, 0.40f, 0.62f, 0.82f, 1};

    t = clamp01(t);
    int i = 0;
    while (i < 4 && t > stops[i + 1]) {
        ++i;
    }
    const float *a = model->back_colors[i];
    const float *b = model->back_colors[i + 1];
    struct rgb from = {a[0], a[1], a[2]};
    struct rgb to = {b[0], b[1], b[2]};
    return mix(from, to, clamp01((t - stops[i]) / (stops[i + 1] - stops[i])));
}

// a mark printed on the back, lighter than a dark back and darker than a light
// one
static struct rgb
get_mark_color(struct rgb back, float amount) {
    float luminance = 0.3f * back.r + 0.6f * back.g + 0.1f * back.b;
    struct rgb toward = {255, 255, 255};
    if (luminance > 90) {
        toward.r = toward.g = toward.b = 0;
    }
    return mix(back, toward, amount);
}

// slightly diagonal, lighter towards the top left
static struct rgb
get_back_base_color(const struct sc_phone3d_model *model, float u, float v) {
    return get_back_gradient(model, v * 0.94f + u * 0.10f - 0.03f);
}

SDL_FColor
sc_phone3d_skin_get_back_color(const struct sc_phone3d_model *model, float u,
                               float v) {
    struct rgb c = get_back_base_color(model, u, v);
    SDL_FColor color = {c.r / 255, c.g / 255, c.b / 255, 1};
    return color;
}

// The wordmark letters, as polylines in a unit square (ended by x < 0)
static const float LETTER_S[][2] = {
    {1, .10f}, {.88f, 0}, {.13f, 0}, {0, .12f}, {0, .38f}, {.13f, .5f},
    {.87f, .5f}, {1, .62f}, {1, .88f}, {.87f, 1}, {.12f, 1}, {0, .90f},
    {-1, 0},
};
static const float LETTER_A[][2] = {
    {0, 1}, {.41f, 0}, {.59f, 0}, {1, 1}, {-1, 0},
};
static const float LETTER_M[][2] = {
    {0, 1}, {.07f, 0}, {.5f, .88f}, {.93f, 0}, {1, 1}, {-1, 0},
};
static const float LETTER_U[][2] = {
    {0, 0}, {0, .84f}, {.17f, 1}, {.83f, 1}, {1, .84f}, {1, 0}, {-1, 0},
};
static const float LETTER_N[][2] = {
    {0, 1}, {0, 0}, {1, 1}, {1, 0}, {-1, 0},
};
static const float LETTER_G[][2] = {
    {1, .12f}, {.86f, 0}, {.15f, 0}, {0, .15f}, {0, .85f}, {.15f, 1},
    {.85f, 1}, {1, .85f}, {1, .53f}, {.54f, .53f}, {-1, 0},
};

#define LOGO_LETTERS 7
#define LOGO_LETTER_WIDTH 2.7f
#define LOGO_LETTER_HEIGHT 3.0f
#define LOGO_SPACING 3.52f
#define LOGO_HALF_STROKE 0.29f
#define LOGO_WIDTH ((LOGO_LETTERS - 1) * LOGO_SPACING + LOGO_LETTER_WIDTH)
#define LOGO_CENTER_Y 132.9f

// distance from a point to the wordmark strokes, the point being relative to
// its top-left corner
static float
get_logo_distance(float x, float y) {
    static const float (*const letters[LOGO_LETTERS])[2] = {
        LETTER_S, LETTER_A, LETTER_M, LETTER_S, LETTER_U, LETTER_N, LETTER_G,
    };

    float best = 1000;
    for (int i = 0; i < LOGO_LETTERS; ++i) {
        float lx = x - i * LOGO_SPACING;
        if (lx < -1 || lx > LOGO_LETTER_WIDTH + 1) {
            continue;
        }
        const float (*p)[2] = letters[i];
        for (int k = 1; p[k][0] >= 0; ++k) {
            float ax = p[k - 1][0] * LOGO_LETTER_WIDTH;
            float ay = p[k - 1][1] * LOGO_LETTER_HEIGHT;
            float dx = p[k][0] * LOGO_LETTER_WIDTH - ax;
            float dy = p[k][1] * LOGO_LETTER_HEIGHT - ay;
            float len2 = dx * dx + dy * dy;
            float t = len2 > 0 ? clamp01(((lx - ax) * dx + (y - ay) * dy) / len2)
                               : 0;
            best = fminf(best, hypotf(lx - ax - t * dx, y - ay - t * dy));
        }
    }
    return best;
}

// deterministic noise in [-1; 1]
static float
noise(uint32_t x, uint32_t y) {
    uint32_t h = x * 374761393u + y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h ^ (h >> 16)) & 0xFFFF) / 32767.5f - 1;
}

// the "G" of the Pixel, centered on (0, 0)
static float
get_g_distance(float x, float y) {
    const float radius = 5.2f;
    float angle = atan2f(y, x);
    // the ring is open on the upper right
    float ring = angle > -0.75f && angle < 0 ? 100
                                             : fabsf(hypotf(x, y) - radius);
    float t = clamp01(x / radius);
    float bar = hypotf(x - t * radius, y);
    return fminf(ring, bar);
}

// the coverage of the apple mark, centered on (0, 0)
static float
get_apple_ink(float x, float y) {
    float left = hypotf(x + 2.3f, y + 0.8f) - 4.2f;
    float right = hypotf(x - 2.3f, y + 0.8f) - 4.2f;
    float low_left = hypotf(x + 1.8f, y - 2.2f) - 3.8f;
    float low_right = hypotf(x - 1.8f, y - 2.2f) - 3.8f;
    float body = fminf(fminf(left, right), fminf(low_left, low_right));
    float bite = hypotf(x - 7.4f, y + 0.2f) - 3.1f;
    body = fmaxf(body, -bite);

    // the leaf, tilted
    float lx = (x - 1.3f) * 0.707f - (y + 7.4f) * 0.707f;
    float ly = (x - 1.3f) * 0.707f + (y + 7.4f) * 0.707f;
    float leaf = (hypotf(lx / 2.4f, ly / 1.15f) - 1) * 1.15f;

    return 1 - smooth(-0.07f, 0.07f, fminf(body, leaf));
}

SDL_Texture *
sc_phone3d_skin_create_back(SDL_Renderer *renderer,
                            const struct sc_phone3d_model *model) {
    float width_mm = 2 * model->half_width;
    float height_mm = 2 * model->half_height;
    int w = width_mm * BACK_PIXELS_PER_MM;
    int h = height_mm * BACK_PIXELS_PER_MM;
    uint8_t *pixels = malloc((size_t) w * h * 4);
    if (!pixels) {
        LOG_OOM();
        return NULL;
    }

    float logo_left = (width_mm - LOGO_WIDTH) / 2;
    float logo_top = LOGO_CENTER_Y - LOGO_LETTER_HEIGHT / 2;

    for (int py = 0; py < h; ++py) {
        float v = (py + 0.5f) / h;
        float y = v * height_mm;
        for (int px = 0; px < w; ++px) {
            float u = (px + 0.5f) / w;
            float x = u * width_mm;

            struct rgb color = get_back_base_color(model, u, v);

            if (model->style == SC_PHONE3D_STYLE_IPHONE) {
                // the glass window below the camera plateau
                float qx = fabsf(x - width_mm / 2) - (width_mm / 2 - 5 - 9);
                float qy = fabsf(y - 97) - (47 - 9);
                float d = hypotf(fmaxf(qx, 0), fmaxf(qy, 0))
                        + fminf(fmaxf(qx, qy), 0) - 9;
                struct rgb white = {255, 255, 255};
                color = mix(color, white, 0.10f * (1 - smooth(-0.1f, 0.1f, d)));

                float ink = get_apple_ink(x - width_mm / 2, y - 83);
                float luminance =
                    0.3f * color.r + 0.6f * color.g + 0.1f * color.b;
                struct rgb mark = get_mark_color(color, 0.22f);
                if (luminance <= 170) {
                    mark = mix(color, white, 0.55f);
                }
                color = mix(color, mark, ink);
            } else if (model->style == SC_PHONE3D_STYLE_PIXEL) {
                float d = get_g_distance(x - width_mm / 2, y - 79);
                float ink = 1 - smooth(0.62f, 0.76f, d);
                float luminance =
                    0.3f * color.r + 0.6f * color.g + 0.1f * color.b;
                struct rgb white = {255, 255, 255};
                struct rgb mark = luminance <= 180
                                ? mix(color, white, 0.55f)
                                : get_mark_color(color, 0.22f);
                color = mix(color, mark, 0.85f * ink);
            } else if (y > logo_top - 1
                    && y < logo_top + LOGO_LETTER_HEIGHT + 1) {
                float d = get_logo_distance(x - logo_left, y - logo_top);
                float ink = 1 - smooth(LOGO_HALF_STROKE - 0.06f,
                                       LOGO_HALF_STROKE + 0.06f, d);
                struct rgb printed = get_mark_color(color, 0.30f);
                color = mix(color, printed, ink);
            }

            // frosted glass grain
            float grain = 3.2f * noise(px / 2, py / 2) + 1.6f * noise(px, py);
            color.r += grain;
            color.g += grain;
            color.b += grain;

            put_pixel(&pixels[(py * w + px) * 4], color, 1);
        }
    }

    SDL_Texture *texture = create_texture(renderer, pixels, w, h);
    free(pixels);
    return texture;
}

// a soft light spot, at (cx, cy) with radius r
static float
spot(float x, float y, float cx, float cy, float r) {
    float d = hypotf(x - cx, y - cy) / r;
    return d < 1 ? (1 - d * d) * (1 - d * d) : 0;
}

SDL_Texture *
sc_phone3d_skin_create_lens(SDL_Renderer *renderer) {
    uint8_t *pixels = malloc(LENS_SIZE * LENS_SIZE * 4);
    if (!pixels) {
        LOG_OOM();
        return NULL;
    }

    const float texel = 2.f / LENS_SIZE;
    for (int py = 0; py < LENS_SIZE; ++py) {
        float y = (py + 0.5f) * texel - 1;
        for (int px = 0; px < LENS_SIZE; ++px) {
            float x = (px + 0.5f) * texel - 1;
            float r = hypotf(x, y);
            // 1 at the top left, -1 at the bottom right
            float light = r > 0 ? -(x + y) / (r * 1.41421f) : 0;

            // machined metal rim
            struct rgb rim = {62, 61, 72};
            float shine = fmaxf(0, light);
            float back_shine = fmaxf(0, -light);
            rim.r += 80 * shine * shine + 30 * back_shine;
            rim.g += 80 * shine * shine + 30 * back_shine;
            rim.b += 92 * shine * shine + 36 * back_shine;

            // black cover glass, then the optics
            struct rgb glass = {9, 9, 12};
            struct rgb color = mix(glass, rim, smooth(0.885f, 0.905f, r));

            float groove = smooth(0.835f, 0.855f, r)
                         - smooth(0.885f, 0.905f, r);
            struct rgb black = {3, 3, 4};
            color = mix(color, black, groove);

            struct rgb ring = {24, 24, 31};
            float step = smooth(0.57f, 0.59f, r) - smooth(0.62f, 0.64f, r);
            color = mix(color, ring, step);

            struct rgb inner = {16, 15, 23};
            color = mix(inner, color, smooth(0.34f, 0.37f, r));
            struct rgb core = {7, 9, 24};
            color = mix(core, color, smooth(0.21f, 0.24f, r));

            // reflections: blue and violet in the lens, faint arc on the glass
            float blue = spot(x, y, -0.09f, -0.08f, 0.14f);
            float violet = spot(x, y, 0.10f, 0.11f, 0.10f);
            float pin = spot(x, y, -0.12f, -0.11f, 0.05f);
            float halo = spot(x, y, 0, 0, 0.33f);
            color.r += 40 * blue + 80 * violet + 150 * pin + 4 * halo;
            color.g += 60 * blue + 30 * violet + 165 * pin + 6 * halo;
            color.b += 190 * blue + 140 * violet + 220 * pin + 34 * halo;

            float arc = smooth(0.62f, 0.72f, r) * (1 - smooth(0.74f, 0.82f, r))
                      * fmaxf(0, light) * fmaxf(0, light) * fmaxf(0, light);
            color.r += 34 * arc;
            color.g += 36 * arc;
            color.b += 46 * arc;

            float alpha = 1 - smooth(1 - 2 * texel, 1, r);
            put_pixel(&pixels[(py * LENS_SIZE + px) * 4], color, alpha);
        }
    }

    SDL_Texture *texture = create_texture(renderer, pixels, LENS_SIZE,
                                          LENS_SIZE);
    free(pixels);
    return texture;
}

// a soft bump centered at 0, of half width about w
static float
bump(float d, float w) {
    return expf(-(d / w) * (d / w));
}

SDL_Texture *
sc_phone3d_skin_create_reflection(SDL_Renderer *renderer, bool screen) {
    uint8_t pixels[REFLECTION_SIZE * 2 * 4];

    float range = screen ? SC_PHONE3D_SCREEN_REFLECTION_RANGE
                         : SC_PHONE3D_BACK_REFLECTION_RANGE;
    for (int i = 0; i < REFLECTION_SIZE; ++i) {
        float d = ((i + 0.5f) / REFLECTION_SIZE - 0.5f) * range;
        // a soft reflection without any hard edge: wider on the frosted back
        // than on the polished screen glass
        float alpha = screen ? bump(d, 0.45f) : bump(d, 0.62f);
        struct rgb white = {255, 255, 255};
        put_pixel(&pixels[i * 4], white, alpha);
        put_pixel(&pixels[(REFLECTION_SIZE + i) * 4], white, alpha);
    }

    return create_texture(renderer, pixels, REFLECTION_SIZE, 2);
}

SDL_Texture *
sc_phone3d_skin_create_flash(SDL_Renderer *renderer) {
    uint8_t pixels[FLASH_SIZE * FLASH_SIZE * 4];

    const float texel = 2.f / FLASH_SIZE;
    for (int py = 0; py < FLASH_SIZE; ++py) {
        float y = (py + 0.5f) * texel - 1;
        for (int px = 0; px < FLASH_SIZE; ++px) {
            float x = (px + 0.5f) * texel - 1;
            float r = hypotf(x, y);

            struct rgb center = {252, 244, 218};
            struct rgb edge = {196, 185, 168};
            struct rgb rim = {140, 138, 160};
            struct rgb color = mix(center, edge, smooth(0.1f, 0.75f, r));
            color = mix(color, rim, smooth(0.72f, 0.82f, r));
            float glint = spot(x, y, -0.22f, -0.22f, 0.3f);
            color.r += 20 * glint;
            color.g += 24 * glint;
            color.b += 30 * glint;

            float alpha = 1 - smooth(1 - 3 * texel, 1, r);
            put_pixel(&pixels[(py * FLASH_SIZE + px) * 4], color, alpha);
        }
    }

    return create_texture(renderer, pixels, FLASH_SIZE, FLASH_SIZE);
}
