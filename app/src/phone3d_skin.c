#include "phone3d_skin.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "util/log.h"

#define BACK_PIXELS_PER_MM 12
#define LENS_SIZE 288
#define FLASH_SIZE 128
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

// deterministic noise in [-1; 1]
static float
noise(uint32_t x, uint32_t y) {
    uint32_t h = x * 374761393u + y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h ^ (h >> 16)) & 0xFFFF) / 32767.5f - 1;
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

static inline struct rgb
get_material_color(const struct sc_phone3d_material *material) {
    struct rgb c = {255 * material->r, 255 * material->g, 255 * material->b};
    return c;
}

// signed distance to a rounded rectangle centered on (0, 0), negative inside
//
// It is exact for circular corners (power 2) and approximate for the others.
static float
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

// the metal in another light (see sc_phone3d_model_light())
static struct rgb
get_metal(const struct sc_phone3d_material *metal, float diffuse, float white) {
    struct rgb c = {
        255 * sc_phone3d_model_light(metal->r, diffuse, white),
        255 * sc_phone3d_model_light(metal->g, diffuse, white),
        255 * sc_phone3d_model_light(metal->b, diffuse, white),
    };
    return c;
}

// the bare metal around the glass of the iPhone, lit like its frame
static struct rgb
get_bare_metal(const struct sc_phone3d_model *model, float v) {
    return get_metal(&model->frame, 1 - SC_PHONE3D_METAL_FALLOFF * (2 * v - 1),
                     0);
}

// the glass, lighter towards the top left
static struct rgb
get_glass_color(const struct sc_phone3d_model *model, float u, float v) {
    float shift = model->back_slope * model->half_width / model->half_height;
    return get_back_gradient(model, (v + shift * u) / (1 + shift));
}

SDL_FColor
sc_phone3d_skin_get_back_color(const struct sc_phone3d_model *model, float u,
                               float v) {
    // the glass of the iPhone does not reach its edges
    struct rgb c = model->style == SC_PHONE3D_STYLE_IPHONE
                 ? get_bare_metal(model, v)
                 : get_glass_color(model, u, v);
    SDL_FColor color = {c.r / 255, c.g / 255, c.b / 255, 1};
    return color;
}

// The marks of the makers, as SVG paths (M, m, L, l, H, h, V, v, C, c, S, s, Z
// and z commands). They are trademarks of their owners.
static const char SAMSUNG_MARK[] =
    "M19.8166 10.2808l.0459 2.6934h-.023l-.7793-2.6934h-1.2837v3.3925h.8481"
    "l-.0458-2.785h.023l.8366 2.785h1.2264v-3.3925z"
    "m-16.149 0l-.6418 3.427h.9284l.4699-3.1175h.0229l.4585 3.1174h.9169"
    "l-.6304-3.4269z"
    "m5.1805 0l-.424 2.6132h-.023l-.424-2.6132H6.5788l-.0688 3.427h.8596"
    "l.0229-3.0832h.0114l.573 3.0831h.8711l.5731-3.083h.023l.0228 3.083h.8596"
    "l-.0802-3.4269z"
    "m-7.2664 2.4527c.0343.0802.0229.1949.0114.2522"
    "-.0229.1146-.1031.2292-.3324.2292-.2177 0-.3438-.126-.3438-.3095v-.3323H0"
    "v.2636c0 .7679.6074.9971 1.2493.9971.6189 0 1.1346-.2178 1.2149-.7794"
    ".0458-.298.0114-.4928 0-.5616-.1605-.722-1.467-.9283-1.5588-1.3295"
    "-.0114-.0688-.0114-.1375 0-.1834.023-.1146.1032-.2292.3095-.2292"
    ".2063 0 .321.126.321.3095v.2063h.8595v-.2407c0-.745-.6762-.8596-1.1576-.8596"
    "-.6074 0-1.1117.2063-1.2034.7564-.023.149-.0344.2866.0114.4585"
    ".1376.7106 1.364.9169 1.5358 1.3524"
    "m11.152 0c.0343.0803.0228.1834.0114.2522"
    "-.023.1146-.1032.2292-.3324.2292-.2178 0-.3438-.126-.3438-.3095v-.3323h-.917"
    "v.2636c0 .7564.596.9857 1.2379.9857.6189 0 1.1232-.2063 1.2034-.7794"
    ".0459-.298.0115-.4814 0-.5616-.1375-.7106-1.4327-.9284-1.5243-1.318"
    "-.0115-.0688-.0115-.1376 0-.1835.0229-.1146.1031-.2292.3094-.2292"
    ".1948 0 .321.126.321.3095v.2063h.848v-.2407c0-.745-.6647-.8596-1.146-.8596"
    "-.6075 0-1.1004.1948-1.192.7564-.023.149-.023.2866.0114.4585"
    ".1376.7106 1.341.9054 1.513 1.3524"
    "m2.8882.4585c.2407 0 .3094-.1605.3323-.2522.0115-.0343.0115-.0917.0115-.126"
    "v-2.533h.871v2.4642c0 .0688 0 .1948-.0114.2292"
    "-.0573.6419-.5616.8482-1.192.8482-.6303 0-1.1346-.2063-1.192-.8482"
    " 0-.0344-.0114-.1604-.0114-.2292v-2.4642h.871v2.533"
    "c0 .0458 0 .0916.0115.126 0 .0917.0688.2522.3095.2522"
    "m7.1518-.0344c.2522 0 .3324-.1605.3553-.2522.0115-.0343.0115-.0917.0115-.126"
    "v-.4929h-.3553v-.5043H24v.917c0 .0687 0 .1145-.0115.2292"
    "-.0573.6303-.596.8481-1.2034.8481-.6075 0-1.1461-.2178-1.2034-.8481"
    "-.0115-.1147-.0115-.1605-.0115-.2293v-1.444"
    "c0-.0574.0115-.172.0115-.2293.0802-.6419.596-.8482 1.2034-.8482"
    "s1.1347.2063 1.2034.8482c.0115.1031.0115.2292.0115.2292v.1146h-.8596v-.1948"
    "s0-.0803-.0115-.1261c-.0114-.0802-.0802-.2521-.3438-.2521"
    "-.2521 0-.321.1604-.3438.2521-.0115.0459-.0115.1032-.0115.1605v1.5702"
    "c0 .0458 0 .0916.0115.126 0 .0917.0917.2522.3323.2522";

static const char APPLE_MARK[] =
    "M12.152 6.896c-.948 0-2.415-1.078-3.96-1.04-2.04.027-3.91 1.183-4.961 3.014"
    "-2.117 3.675-.546 9.103 1.519 12.09 1.013 1.454 2.208 3.09 3.792 3.039"
    " 1.52-.065 2.09-.987 3.935-.987 1.831 0 2.35.987 3.96.948"
    " 1.637-.026 2.676-1.48 3.676-2.948 1.156-1.688 1.636-3.325 1.662-3.415"
    "-.039-.013-3.182-1.221-3.22-4.857-.026-3.04 2.48-4.494 2.597-4.559"
    "-1.429-2.09-3.623-2.324-4.39-2.376-2-.156-3.675 1.09-4.61 1.09z"
    "M15.53 3.83c.843-1.012 1.4-2.427 1.245-3.83-1.207.052-2.662.805-3.532 1.818"
    "-.78.896-1.454 2.338-1.273 3.714 1.338.104 2.715-.688 3.559-1.701";

#define PATH_CAPACITY 1024
#define CURVE_STEPS 8

struct path {
    int count;
    float x[PATH_CAPACITY];
    float y[PATH_CAPACITY];
    bool start[PATH_CAPACITY]; // the first point of a closed contour
    float min_x, max_x, min_y, max_y;
};

static void
path_add(struct path *path, float x, float y, bool start) {
    if (path->count == PATH_CAPACITY) {
        return;
    }
    if (!path->count) {
        path->min_x = path->max_x = x;
        path->min_y = path->max_y = y;
    }
    path->min_x = fminf(path->min_x, x);
    path->max_x = fmaxf(path->max_x, x);
    path->min_y = fminf(path->min_y, y);
    path->max_y = fmaxf(path->max_y, y);
    path->x[path->count] = x;
    path->y[path->count] = y;
    path->start[path->count++] = start;
}

// SVG numbers may follow each other without any separator (".5-1.2.3")
static bool
read_number(const char **p, float *value) {
    while (**p == ' ' || **p == ',') {
        ++*p;
    }
    const char *s = *p;
    float sign = 1;
    if (*s == '-') {
        sign = -1;
        ++s;
    }
    float v = 0;
    float unit = 1;
    bool any = false;
    bool decimals = false;
    for (;; ++s) {
        if (*s >= '0' && *s <= '9') {
            v = v * 10 + (*s - '0');
            unit *= decimals ? 0.1f : 1;
            any = true;
        } else if (*s == '.' && !decimals) {
            decimals = true;
        } else {
            break;
        }
    }
    if (!any) {
        return false;
    }
    *p = s;
    *value = sign * v * unit;
    return true;
}

static void
path_parse(struct path *path, const char *d) {
    path->count = 0;
    float x = 0, y = 0; // the current point
    float sx = 0, sy = 0; // the start of the contour
    float cx = 0, cy = 0; // the last control point
    char command = 'M';

    while (*d) {
        if (strchr("MmLlHhVvCcSsZz ", *d)) {
            if (*d != ' ') {
                command = *d;
            }
            ++d;
            if (command == 'z' || command == 'Z') {
                x = sx;
                y = sy;
            }
            continue;
        }

        bool relative = command >= 'a';
        float ox = relative ? x : 0;
        float oy = relative ? y : 0;
        float n[6];
        int count = strchr("Cc", command) ? 6
                  : strchr("Ss", command) ? 4
                  : strchr("HhVv", command) ? 1
                  : 2;
        for (int i = 0; i < count; ++i) {
            if (!read_number(&d, &n[i])) {
                return; // not expected in the paths above
            }
        }

        if (count >= 4) {
            float x0 = x;
            float y0 = y;
            float x1 = count == 6 ? ox + n[0] : 2 * x - cx;
            float y1 = count == 6 ? oy + n[1] : 2 * y - cy;
            cx = ox + n[count - 4];
            cy = oy + n[count - 3];
            x = ox + n[count - 2];
            y = oy + n[count - 1];
            for (int i = 1; i <= CURVE_STEPS; ++i) {
                float t = (float) i / CURVE_STEPS;
                float s = 1 - t;
                float a = s * s * s;
                float b = 3 * s * s * t;
                float c = 3 * s * t * t;
                float e = t * t * t;
                path_add(path, a * x0 + b * x1 + c * cx + e * x,
                         a * y0 + b * y1 + c * cy + e * y, false);
            }
            continue;
        }

        if (command == 'H' || command == 'h') {
            x = ox + n[0];
        } else if (command == 'V' || command == 'v') {
            y = oy + n[0];
        } else {
            x = ox + n[0];
            y = oy + n[1];
        }
        cx = x;
        cy = y;
        bool start = command == 'M' || command == 'm';
        path_add(path, x, y, start);
        if (start) {
            sx = x;
            sy = y;
            // the next points of a move are lines
            command = relative ? 'l' : 'L';
        }
    }
}

struct crossing {
    float x;
    int direction;
};

static int
compare_crossings(const void *pa, const void *pb) {
    const struct crossing *a = pa;
    const struct crossing *b = pb;
    return a->x < b->x ? -1 : a->x > b->x;
}

// Fill the path in a buffer of coverages (from 0 to 1), scaled to the given
// width and centered on (center_x, center_y), all in pixels
static void
path_fill(const struct path *path, float *ink, int w, int h, float center_x,
          float center_y, float width) {
    #define SUBROWS 8
    #define MAX_CROSSINGS 64
    float zoom = width / (path->max_x - path->min_x);
    float ox = center_x - zoom * (path->min_x + path->max_x) / 2;
    float oy = center_y - zoom * (path->min_y + path->max_y) / 2;
    int first = fmaxf(0, floorf(oy + zoom * path->min_y));
    int last = fminf(h - 1, ceilf(oy + zoom * path->max_y));

    for (int sub = first * SUBROWS; sub < (last + 1) * SUBROWS; ++sub) {
        float y = ((sub + 0.5f) / SUBROWS - oy) / zoom;
        struct crossing crossings[MAX_CROSSINGS];
        int count = 0;
        int start = 0;
        for (int i = 0; i < path->count && count < MAX_CROSSINGS; ++i) {
            if (path->start[i]) {
                start = i;
            }
            bool closing = i + 1 == path->count || path->start[i + 1];
            int j = closing ? start : i + 1;
            float y0 = path->y[i];
            float y1 = path->y[j];
            if ((y0 <= y) == (y1 <= y)) {
                continue;
            }
            float t = (y - y0) / (y1 - y0);
            float x = path->x[i] + t * (path->x[j] - path->x[i]);
            crossings[count].x = ox + zoom * x;
            crossings[count++].direction = y1 > y0 ? 1 : -1;
        }
        qsort(crossings, count, sizeof(*crossings), compare_crossings);

        int winding = 0;
        for (int i = 0; i + 1 < count; ++i) {
            winding += crossings[i].direction;
            if (!winding) {
                continue;
            }
            float from = fmaxf(0, crossings[i].x);
            float to = fminf(w, crossings[i + 1].x);
            for (int px = from; px < to; ++px) {
                float covered = fminf(px + 1, to) - fmaxf(px, from);
                ink[(sub / SUBROWS) * w + px] += covered / SUBROWS;
            }
        }
    }
}

// the "G" of the Pixel, centered on (0, 0): a ring open at the upper right, and
// a bar from its middle to its right
static bool
is_in_g(float x, float y) {
    float r = hypotf(x, y);
    if (r > 6.93f) {
        return false;
    }
    if (x > 0 && fabsf(y) < 1.53f) {
        return true;
    }
    bool open = x > 0 && y < 0 && x + y > -0.24f;
    return r > 3.87f && !open;
}

static float
get_g_ink(float x, float y) {
    if (hypotf(x, y) > 7.2f) {
        return 0;
    }
    #define SAMPLES 4
    int inside = 0;
    for (int i = 0; i < SAMPLES * SAMPLES; ++i) {
        float dx = ((i % SAMPLES + 0.5f) / SAMPLES - 0.5f) / BACK_PIXELS_PER_MM;
        float dy = ((i / SAMPLES + 0.5f) / SAMPLES - 0.5f) / BACK_PIXELS_PER_MM;
        inside += is_in_g(x + dx, y + dy);
    }
    return (float) inside / (SAMPLES * SAMPLES);
}

static struct rgb
get_galaxy_back(const struct sc_phone3d_model *model, float x, float y,
                float ink) {
    struct rgb color = get_glass_color(model, x / (2 * model->half_width),
                                       y / (2 * model->half_height));
    // the wordmark is barely darker than the glass
    return lighten(color, -ink * (4 + 0.04f * color.g));
}

static struct rgb
get_pixel_back(const struct sc_phone3d_model *model, float x, float y) {
    float dx = x - model->half_width;
    float bar = get_rect_distance(dx, y - SC_PHONE3D_BAR_TOP,
                                  SC_PHONE3D_BAR_HALF_WIDTH,
                                  SC_PHONE3D_BAR_HALF_HEIGHT,
                                  SC_PHONE3D_BAR_HALF_HEIGHT, 2);
    if (bar < 0) {
        // the blasted metal of the camera bar
        float t = (y - SC_PHONE3D_BAR_TOP) / SC_PHONE3D_BAR_HALF_HEIGHT;
        return scale(get_material_color(&model->ring), 0.985f - 0.045f * t);
    }

    struct rgb color = get_glass_color(model, x / (2 * model->half_width),
                                       y / (2 * model->half_height));

    // the mark is polished: it reflects the light above, and the dark below
    float gy = y - 76.4f;
    float ink = get_g_ink(dx, gy);
    if (ink > 0) {
        struct rgb white = {255, 255, 255};
        struct rgb light = mix(color, white, 0.30f);
        struct rgb dark = scale(color, 0.27f);
        float t = smooth(-0.9f, 1.6f, 0.55f * dx + 0.9f * gy - 1.4f);
        color = mix(color, mix(light, dark, t), ink);
    }
    return color;
}

static struct rgb
get_iphone_back(const struct sc_phone3d_model *model, float x, float y,
                float ink, float grain) {
    float plateau = get_rect_distance(x - SC_PHONE3D_PLATEAU_LEFT,
                                      y - SC_PHONE3D_PLATEAU_TOP,
                                      SC_PHONE3D_PLATEAU_HALF_WIDTH,
                                      SC_PHONE3D_PLATEAU_HALF_HEIGHT,
                                      SC_PHONE3D_PLATEAU_RADIUS,
                                      model->corner_power);
    if (plateau < 0.2f) {
        // satin metal, lighter at the top left and darker at the bottom right
        float d = y + 0.5f * x;
        float light = 0.45f * (1 - smooth(12, 62, d));
        // the light catches its left edge
        light += 0.70f * smooth(-1.4f, 0, plateau) * (1 - smooth(4, 12, x));
        struct rgb color = get_metal(&model->frame,
                                     1 + 0.6f * light - 0.10f * smooth(50, 90, d),
                                     0.34f * light);
        return lighten(color, 5 * grain);
    }

    // the glass below, in the metal
    float d = get_rect_distance(x - 35.925f, y - 97.45f, 32.075f, 48.75f, 13.7f,
                                model->corner_power);
    struct rgb metal =
        lighten(get_bare_metal(model, y / (2 * model->half_height)), 5 * grain);
    struct rgb glass = get_glass_color(model, x / (2 * model->half_width),
                                       y / (2 * model->half_height));
    // the mark is only a different finish of the glass
    glass = lighten(glass, 1.5f * grain - 14 * ink);
    struct rgb color = mix(glass, metal, smooth(-0.04f, 0.04f, d));

    // the seam between them, its lower edge catching the light
    float seam = (d - 0.02f) / 0.09f;
    float edge = (d + 0.22f) / 0.12f;
    color = scale(color, 1 - 0.10f * expf(-seam * seam));
    return lighten(color, 7 * expf(-edge * edge));
}

SDL_Texture *
sc_phone3d_skin_create_back(SDL_Renderer *renderer,
                            const struct sc_phone3d_model *model) {
    int w = 2 * model->half_width * BACK_PIXELS_PER_MM;
    int h = 2 * model->half_height * BACK_PIXELS_PER_MM;
    uint8_t *pixels = malloc((size_t) w * h * 4);
    float *ink = calloc((size_t) w * h, sizeof(*ink));
    struct path *path = malloc(sizeof(*path));
    if (!pixels || !ink || !path) {
        LOG_OOM();
        free(pixels);
        free(ink);
        free(path);
        return NULL;
    }

    if (model->style == SC_PHONE3D_STYLE_GALAXY) {
        path_parse(path, SAMSUNG_MARK);
        path_fill(path, ink, w, h, model->half_width * BACK_PIXELS_PER_MM,
                  133.4f * BACK_PIXELS_PER_MM, 23.8f * BACK_PIXELS_PER_MM);
    } else if (model->style == SC_PHONE3D_STYLE_IPHONE) {
        path_parse(path, APPLE_MARK);
        path_fill(path, ink, w, h, 36.03f * BACK_PIXELS_PER_MM,
                  95.3f * BACK_PIXELS_PER_MM, 16.32f * BACK_PIXELS_PER_MM);
    }

    for (int py = 0; py < h; ++py) {
        float y = (py + 0.5f) / BACK_PIXELS_PER_MM;
        for (int px = 0; px < w; ++px) {
            float x = (px + 0.5f) / BACK_PIXELS_PER_MM;
            float mark = clamp01(ink[py * w + px]);

            // the grain of the frosted glass and of the blasted metal
            float grain = 0.6f * noise(px / 2, py / 2) + 0.4f * noise(px, py);

            struct rgb color;
            switch (model->style) {
                case SC_PHONE3D_STYLE_GALAXY:
                    color = lighten(get_galaxy_back(model, x, y, mark), grain);
                    break;
                case SC_PHONE3D_STYLE_PIXEL:
                    color = lighten(get_pixel_back(model, x, y), 1.5f * grain);
                    break;
                default:
                    color = get_iphone_back(model, x, y, mark, grain);
                    break;
            }
            put_pixel(&pixels[(py * w + px) * 4], color, 1);
        }
    }

    SDL_Texture *texture = create_texture(renderer, pixels, w, h);
    free(pixels);
    free(ink);
    free(path);
    return texture;
}

// a soft light spot, at (cx, cy) with radius r
static float
spot(float x, float y, float cx, float cy, float r) {
    float d = hypotf(x - cx, y - cy) / r;
    return d < 1 ? (1 - d * d) * (1 - d * d) : 0;
}

// a soft bump centered at 0, of half width about w
static float
bump(float d, float w) {
    return expf(-(d / w) * (d / w));
}

static inline void
add_light(struct rgb *color, float r, float g, float b, float amount) {
    color->r += r * amount;
    color->g += g * amount;
    color->b += b * amount;
}

// The lenses below are painted from the coordinates (x, y) in millimeters from
// their center, r being the distance to it, and light the direction: 1 towards
// the top left, -1 towards the bottom right

// tile 0 and 2: a wide lens; tile 1: the folded one, without any visible optics
static struct rgb
paint_galaxy_lens(int tile, float x, float y, float r, float light,
                  float *alpha) {
    float radius = tile ? 4.25f : 7.7f;
    *alpha = 1 - smooth(radius - 0.06f, radius, r);

    float edge = r / radius;
    struct rgb color = {11, 11, 11};
    color = lighten(color, 13 * light * edge);
    if (tile == 1) {
        add_light(&color, 0, 0, 14, spot(x, y, 0.3f, 1.8f, 1.6f));
        add_light(&color, 0, 0, 10, spot(x, y, 0.4f, -1.8f, 1.6f));
        return color;
    }

    // the optics are smaller behind the small lens
    float z = tile ? 0.62f : 1;
    x /= z;
    y /= z;
    r /= z;
    struct rgb iris = {7, 7, 10};
    color = mix(iris, color, smooth(2.2f, 2.8f, r));
    float low = fmaxf(0, -light);
    color = lighten(color, 40 * bump(r - 3.05f, 0.33f) * low * low);

    // the two reflections of the light
    add_light(&color, 14, 30, 170, spot(x, y, -0.85f, -0.75f, 1.15f));
    add_light(&color, 120, 160, 150, spot(x, y, -0.70f, -0.66f, 0.42f));
    add_light(&color, 22, 38, 215, spot(x, y, 1.02f, 0.88f, 0.72f));
    add_light(&color, 14, 70, 140, spot(x, y, 1.62f, 1.38f, 0.50f));
    add_light(&color, 40, 0, 70, spot(x, y, 0.15f, 0.15f, 0.45f));
    return color;
}

// tile 0: ultra wide; tile 1: wide; tile 2: the folded one, behind a window
static struct rgb
paint_pixel_lens(int tile, float x, float y, float r, float light,
                 float *alpha) {
    struct rgb color = {9, 9, 10};
    // 1 towards the bottom left
    float left = r > 0 ? (y - x) / (r * 1.41421f) : 0;
    if (tile == 2) {
        float d = get_rect_distance(x, y, 3.45f, 4.75f, 1.05f, 2);
        *alpha = 1 - smooth(0.05f, 0.35f, d);
        color = lighten(color, 5 * (1 - smooth(-0.1f, 0.1f, d))
                                 + 9 * bump(d, 0.10f));
        add_light(&color, 34, 14, 62, spot(x, y, 0.45f, -0.9f, 2.0f));
        add_light(&color, 8, 10, 34, spot(x, y, -0.5f, 0.9f, 2.2f));
        return color;
    }

    float disc = tile ? 4.9f : 3.1f;
    float iris = tile ? 2.55f : 1.65f;
    *alpha = 1 - smooth(1.13f * disc, 1.18f * disc, r);
    color = lighten(color, 6 * bump(r - 1.10f * disc, 0.12f));

    struct rgb ring = {27, 27, 28};
    ring = lighten(ring, 20 * fmaxf(0, left) * smooth(0.6f, 0.95f, r / disc));
    ring = lighten(ring, -8 * fmaxf(0, -left));
    color = mix(ring, color, smooth(disc - 0.06f, disc + 0.06f, r));
    color = lighten(color, -12 * bump(r - 0.72f * disc, 0.10f));

    // blue on the left of the glass, purple on its right
    struct rgb blue = {24, 34, 84};
    struct rgb purple = {54, 26, 82};
    struct rgb optics = mix(blue, purple, smooth(-0.8f, 0.8f, x / iris));
    optics = scale(optics, 1 - 0.55f * smooth(0.5f, 1, r / iris));
    float upper = r > 0 ? fmaxf(0, (x - y) / (r * 1.41421f)) : 0;
    add_light(&optics, 90, 52, 104,
              bump(r / iris - 0.80f, 0.16f) * upper * upper);
    add_light(&optics, 20, 34, 70,
              bump(r / iris - 0.80f, 0.20f) * fmaxf(0, left));
    color = mix(optics, color, smooth(iris - 0.05f, iris + 0.05f, r));
    add_light(&color, 6, 6, 170, spot(x, y, 0.2f, -0.1f, 0.34f));
    (void) light;
    return color;
}

// tile 0: ultra wide; tile 1: wide; tile 2: telephoto
static struct rgb
paint_iphone_lens(int tile, float x, float y, float r, float light,
                  float *alpha) {
    *alpha = 1 - smooth(6.98f, 7.05f, r);
    float high = fmaxf(0, light);
    float low = fmaxf(0, -light);

    // the cover glass and its edge
    struct rgb color = {29, 29, 29};
    color = lighten(color, 95 * bump(r - 6.93f, 0.08f) * high * high);
    color = lighten(color, -11 * bump(r - 6.32f, 0.07f));
    color = lighten(color, 34 * bump(r - 6.20f, 0.05f) * low * low);
    color = lighten(color, 16 * bump(r - 6.50f, 0.05f) * high * high);

    if (tile == 0) {
        struct rgb well = {32, 31, 37};
        well = lighten(well, -12 * high * smooth(3.6f, 4.9f, r));
        color = mix(well, color, smooth(4.80f, 4.92f, r));
        struct rgb hump = {37, 37, 42};
        color = mix(hump, color, smooth(2.2f, 2.32f, r));
        color = lighten(color, -14 * bump(r - 2.32f, 0.10f));
        color = lighten(color, 38 * bump(r - 2.18f, 0.09f) * low * low);
        color = lighten(color, -16 * bump(r - 1.22f, 0.16f));
        struct rgb blue = {36, 46, 108};
        color = mix(blue, color, smooth(0.80f, 0.92f, r));
        add_light(&color, 50, 78, 130, spot(x, y, -0.38f, -0.38f, 0.52f));
        add_light(&color, -26, -30, -56, spot(x, y, 0.02f, 0.05f, 0.34f));
        add_light(&color, 190, 185, 150, spot(x, y, 0.26f, 0.16f, 0.24f));
        add_light(&color, 40, 50, 70, bump(r - 0.72f, 0.10f) * low);
    } else if (tile == 1) {
        float t = clamp01(0.5f - 0.5f * light * r / 3.77f);
        struct rgb dark = {21, 21, 24};
        struct rgb lit = {58, 57, 69};
        color = mix(mix(dark, lit, t * t), color, smooth(3.70f, 3.82f, r));
        struct rgb bulb = {34, 34, 37};
        color = mix(bulb, color, smooth(1.70f, 1.80f, r));
        color = lighten(color, -20 * bump(r - 1.86f, 0.13f));
        add_light(&color, 44, 50, 70, bump(r - 2.06f, 0.08f) * low * low);
        add_light(&color, 150, 128, 165, spot(x, y, -0.88f, -0.75f, 0.66f));
        add_light(&color, 60, 50, 74, bump(r - 1.45f, 0.24f) * high);
        add_light(&color, 74, 96, 134,
                  bump(r - 1.42f, 0.22f) * low * low * low);
    } else {
        float t = clamp01(0.5f - 0.5f * light * r / 4.06f);
        struct rgb dark = {22, 21, 24};
        struct rgb lit = {62, 53, 78};
        color = mix(mix(dark, lit, t * t), color, smooth(4.0f, 4.12f, r));
        struct rgb bulb = {33, 42, 54};
        struct rgb rim = {24, 24, 32};
        bulb = mix(bulb, rim, smooth(1.2f, 2.9f, r));
        color = mix(bulb, color, smooth(3.0f, 3.1f, r));
        add_light(&color, 92, 78, 112, bump(r - 2.62f, 0.38f) * high * high);
        add_light(&color, 22, 42, 40, spot(x, y, -1.2f, -1.1f, 1.1f));
        add_light(&color, 150, 88, 124, spot(x, y, 1.72f, 1.48f, 0.72f));
        add_light(&color, 64, 72, 26, spot(x, y, 2.02f, 1.98f, 0.46f));
        add_light(&color, 52, 46, 54, bump(r - 2.98f, 0.07f) * low);
    }
    return color;
}

SDL_Texture *
sc_phone3d_skin_create_lens(SDL_Renderer *renderer,
                            const struct sc_phone3d_model *model) {
    // half of the side of each tile, in millimeters
    static const float extents[][SC_PHONE3D_LENS_TILES] = {
        [SC_PHONE3D_STYLE_GALAXY] = {SC_PHONE3D_GALAXY_LENS_EXTENTS},
        [SC_PHONE3D_STYLE_PIXEL] = {SC_PHONE3D_PIXEL_LENS_EXTENTS},
        [SC_PHONE3D_STYLE_IPHONE] = {SC_PHONE3D_IPHONE_LENS_EXTENTS},
    };

    const int width = SC_PHONE3D_LENS_TILES * LENS_SIZE;
    uint8_t *pixels = malloc(width * LENS_SIZE * 4);
    if (!pixels) {
        LOG_OOM();
        return NULL;
    }

    for (int i = 0; i < width * LENS_SIZE; ++i) {
        int px = i % width;
        int py = i / width;
        int tile = px / LENS_SIZE;
        float texel = 2.f / LENS_SIZE * extents[model->style][tile];
        float x = (px % LENS_SIZE + 0.5f - LENS_SIZE / 2) * texel;
        float y = (py + 0.5f - LENS_SIZE / 2) * texel;
        float r = hypotf(x, y);
        float light = r > 0 ? -(x + y) / (r * 1.41421f) : 0;

        struct rgb color;
        float alpha;
        switch (model->style) {
            case SC_PHONE3D_STYLE_GALAXY:
                color = paint_galaxy_lens(tile, x, y, r, light, &alpha);
                break;
            case SC_PHONE3D_STYLE_PIXEL:
                color = paint_pixel_lens(tile, x, y, r, light, &alpha);
                break;
            default:
                color = paint_iphone_lens(tile, x, y, r, light, &alpha);
                break;
        }
        put_pixel(&pixels[i * 4], color, alpha);
    }

    SDL_Texture *texture = create_texture(renderer, pixels, width, LENS_SIZE);
    free(pixels);
    return texture;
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
sc_phone3d_skin_create_flash(SDL_Renderer *renderer,
                             const struct sc_phone3d_model *model) {
    uint8_t pixels[FLASH_SIZE * FLASH_SIZE * 4];

    const float texel = 2.f / FLASH_SIZE;
    for (int py = 0; py < FLASH_SIZE; ++py) {
        float y = (py + 0.5f) * texel - 1;
        for (int px = 0; px < FLASH_SIZE; ++px) {
            float x = (px + 0.5f) * texel - 1;
            float r = hypotf(x, y);
            float light = r > 0 ? -(x + y) / (r * 1.41421f) : 0;

            struct rgb color;
            if (model->style == SC_PHONE3D_STYLE_GALAXY) {
                // a cream diffuser
                struct rgb edge = {234, 231, 219};
                struct rgb center = {250, 240, 214};
                color = mix(center, edge, smooth(0.1f, 0.9f, r));
                add_light(&color, 14, 0, 4, spot(x, y, -0.35f, -0.25f, 0.5f));
            } else if (model->style == SC_PHONE3D_STYLE_PIXEL) {
                struct rgb edge = {232, 232, 232};
                struct rgb center = {250, 247, 243};
                color = mix(center, edge, smooth(0.1f, 1, r));
            } else {
                // a lens in its ring, with the diode in the middle
                struct rgb glass = {219, 217, 216};
                color = lighten(glass, -16 * light * smooth(0.2f, 0.9f, r));
                color = lighten(color, 7 * (1 - smooth(0.58f, 0.61f, r)));
                struct rgb diode = {221, 208, 198};
                color = mix(diode, color, smooth(0.20f, 0.32f, r));
                color = lighten(color, 16 * spot(x, y, 0.08f, 0.08f, 0.2f));
                color = lighten(color, -38 * bump(r - 0.90f, 0.045f));
                color = lighten(color, -30 * light * smooth(0.92f, 0.98f, r));
            }

            float alpha = 1 - smooth(1 - 3 * texel, 1, r);
            put_pixel(&pixels[(py * FLASH_SIZE + px) * 4], color, alpha);
        }
    }

    return create_texture(renderer, pixels, FLASH_SIZE, FLASH_SIZE);
}
