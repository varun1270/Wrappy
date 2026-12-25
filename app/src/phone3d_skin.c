#include "phone3d_skin.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "phone3d_backs.h"
#include "phone3d_paint.h"
#include "util/log.h"

#define BACK_PIXELS_PER_MM 16
#define DISC_PIXELS_PER_MM 20
#define FLASH_SIZE 128
#define REFLECTION_SIZE 1024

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

static inline struct rgb
get_material_color(const struct sc_phone3d_material *material) {
    struct rgb c = {255 * material->r, 255 * material->g, 255 * material->b};
    return c;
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
get_pixel_back(const struct sc_phone3d_model *model, float x, float y,
               float grain) {
    float dx = x - model->half_width;
    float bar = get_rect_distance(dx, y - SC_PHONE3D_BAR_TOP,
                                  SC_PHONE3D_BAR_HALF_WIDTH,
                                  SC_PHONE3D_BAR_HALF_HEIGHT,
                                  SC_PHONE3D_BAR_HALF_HEIGHT, 2);
    if (bar < 0) {
        // the blasted metal of the camera bar
        float t = (y - SC_PHONE3D_BAR_TOP) / SC_PHONE3D_BAR_HALF_HEIGHT;
        struct rgb metal =
            scale(get_material_color(&model->ring), 0.985f - 0.045f * t);
        return lighten(metal, 17 * grain);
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
    return lighten(color, 12 * grain);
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
        const struct sc_phone3d_material *metal = &model->frame;
        float luminance = (metal->r + metal->g + metal->b) / 3;
        float light = 0.45f * (1 - smooth(12, 62, d));
        // the light catches its left edge
        light += 0.70f * smooth(-1.4f, 0, plateau) * (1 - smooth(4, 12, x));
        struct rgb color = get_metal(metal,
                                     1 + 0.8f * light - 0.15f * smooth(45, 85, d),
                                     0.45f * light * luminance);
        return lighten(color, 12 * grain);
    }

    // the glass below, in the metal
    float d = get_rect_distance(x - 35.925f, y - 97.45f, 32.075f, 48.75f, 13.7f,
                                model->corner_power);
    struct rgb metal =
        lighten(get_bare_metal(model, y / (2 * model->half_height)),
                12 * grain);
    struct rgb glass = get_glass_color(model, x / (2 * model->half_width),
                                       y / (2 * model->half_height));
    // the mark is only a different finish of the glass
    glass = lighten(glass, 8 * grain - 14 * ink);
    struct rgb color = mix(glass, metal, smooth(-0.04f, 0.04f, d));

    // the seam between them, its lower edge catching the light
    float seam = (d - 0.02f) / 0.09f;
    float edge = (d + 0.22f) / 0.12f;
    color = scale(color, 1 - 0.10f * expf(-seam * seam));
    return lighten(color, 7 * expf(-edge * edge));
}

// the grain of the frosted glass and of the blasted metal
static float
get_grain(int px, int py) {
    return 0.6f * smooth_noise(0.6f * px, 0.6f * py) + 0.4f * noise(px, py);
}

// the back of a phone made of many parts, or its round glass over the cameras
static SDL_Texture *
create_from_canvas(SDL_Renderer *renderer, const struct sc_phone3d_model *model,
                   const struct sc_phone3d_disc *disc) {
    struct sc_box area = {0, 0, 2 * model->half_width, 2 * model->half_height};
    if (disc) {
        area.x0 = disc->left - disc->radius;
        area.y0 = disc->top - disc->radius;
        area.x1 = disc->left + disc->radius;
        area.y1 = disc->top + disc->radius;
    }

    struct sc_canvas canvas;
    float density = disc ? DISC_PIXELS_PER_MM : BACK_PIXELS_PER_MM;
    if (!sc_canvas_init(&canvas, area, density)) {
        return NULL;
    }
    size_t count = (size_t) canvas.w * canvas.h;
    uint8_t *pixels = malloc(count * 4);
    if (!pixels) {
        LOG_OOM();
        sc_canvas_destroy(&canvas);
        return NULL;
    }

    if (disc) {
        sc_phone3d_backs_paint_disc(&canvas, model);
    } else {
        sc_phone3d_backs_paint(&canvas, model);
    }
    for (int py = 0; py < canvas.h; ++py) {
        for (int px = 0; px < canvas.w; ++px) {
            int i = py * canvas.w + px;
            struct rgb color = canvas.pixels[i];
            float alpha = 1;
            if (disc) {
                float x = area.x0 + (px + 0.5f) / density;
                float y = area.y0 + (py + 0.5f) / density;
                alpha = sc_phone3d_backs_get_disc_cover(model, x, y);
            } else {
                color = lighten(color, 6 * get_grain(px, py));
            }
            put_pixel(&pixels[4 * i], color, alpha);
        }
    }

    SDL_Texture *texture =
        create_texture(renderer, pixels, canvas.w, canvas.h);
    free(pixels);
    sc_canvas_destroy(&canvas);
    return texture;
}

SDL_Texture *
sc_phone3d_skin_create_back(SDL_Renderer *renderer,
                            const struct sc_phone3d_model *model) {
    if (sc_phone3d_backs_is_detailed(model)) {
        return create_from_canvas(renderer, model, NULL);
    }

    int w = 2 * model->half_width * BACK_PIXELS_PER_MM;
    int h = 2 * model->half_height * BACK_PIXELS_PER_MM;
    uint8_t *pixels = malloc((size_t) w * h * 4);
    float *ink = calloc((size_t) w * h, sizeof(*ink));
    struct sc_path *path = malloc(sizeof(*path));
    if (!pixels || !ink || !path) {
        LOG_OOM();
        free(pixels);
        free(ink);
        free(path);
        return NULL;
    }

    if (model->style == SC_PHONE3D_STYLE_GALAXY) {
        sc_path_parse(path, SAMSUNG_MARK);
        sc_path_fill(path, ink, w, h, model->half_width * BACK_PIXELS_PER_MM,
                  133.4f * BACK_PIXELS_PER_MM, 23.8f * BACK_PIXELS_PER_MM);
    } else if (model->style == SC_PHONE3D_STYLE_IPHONE) {
        sc_path_parse(path, APPLE_MARK);
        sc_path_fill(path, ink, w, h, 36.03f * BACK_PIXELS_PER_MM,
                  95.3f * BACK_PIXELS_PER_MM, 16.32f * BACK_PIXELS_PER_MM);
    }

    for (int py = 0; py < h; ++py) {
        float y = (py + 0.5f) / BACK_PIXELS_PER_MM;
        for (int px = 0; px < w; ++px) {
            float x = (px + 0.5f) / BACK_PIXELS_PER_MM;
            float mark = clamp01(ink[py * w + px]);

            float grain = get_grain(px, py);

            struct rgb color;
            switch (model->style) {
                case SC_PHONE3D_STYLE_GALAXY:
                    color = lighten(get_galaxy_back(model, x, y, mark),
                                    12 * grain);
                    break;
                case SC_PHONE3D_STYLE_PIXEL:
                    color = get_pixel_back(model, x, y, grain);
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

SDL_Texture *
sc_phone3d_skin_create_camera_plate(SDL_Renderer *renderer,
                                   const struct sc_phone3d_model *model) {
    const struct sc_phone3d_disc *disc = sc_phone3d_backs_get_disc(model);
    return disc ? create_from_canvas(renderer, model, disc) : NULL;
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
            } else if (model->style == SC_PHONE3D_STYLE_OPPO) {
                // two warm diodes shining like stars behind a clear cover
                struct rgb cover = {222, 222, 220};
                color = lighten(cover, 14 * light * smooth(0.5f, 1, r));
                color = lighten(color, -30 * bump(r - 0.88f, 0.04f));
                color = lighten(color, 16 * bump(r - 0.78f, 0.05f));
                for (int side = -1; side <= 1; side += 2) {
                    float dx = x - 0.27f * side;
                    float star = 0.10f / (0.08f + fabsf(dx * y) * 14
                                           + 0.5f * hypotf(dx, y));
                    star *= 1 - smooth(0.2f, 0.42f, hypotf(dx, y));
                    add_light(&color, 24, 6, -62, fminf(1, star));
                }
            } else {
                // a lens in its ring, with the diode in the middle
                struct rgb glass = {226, 224, 223};
                color = lighten(glass, -16 * light * smooth(0.2f, 0.9f, r));
                color = lighten(color, 7 * (1 - smooth(0.58f, 0.61f, r)));
                struct rgb diode = {221, 208, 198};
                color = mix(diode, color, smooth(0.20f, 0.32f, r));
                color = lighten(color, 16 * spot(x, y, 0.08f, 0.08f, 0.2f));
                color = lighten(color, -24 * bump(r - 0.90f, 0.045f));
                color = lighten(color, -30 * light * smooth(0.92f, 0.98f, r));
            }

            float alpha = 1 - smooth(1 - 3 * texel, 1, r);
            put_pixel(&pixels[(py * FLASH_SIZE + px) * 4], color, alpha);
        }
    }

    return create_texture(renderer, pixels, FLASH_SIZE, FLASH_SIZE);
}

SDL_Texture *
sc_phone3d_skin_create_flash_light(SDL_Renderer *renderer) {
    uint8_t pixels[FLASH_SIZE * FLASH_SIZE * 4];

    for (int py = 0; py < FLASH_SIZE; ++py) {
        float y = 2 * (py + 0.5f) / FLASH_SIZE - 1;
        for (int px = 0; px < FLASH_SIZE; ++px) {
            float x = 2 * (px + 0.5f) / FLASH_SIZE - 1;
            float d = hypotf(x, y);
            float r = d * SC_PHONE3D_FLASH_LIGHT_RANGE; // 1 at its edge

            // too bright to see the diode, a little warmer at the edge
            struct rgb center = {255, 254, 248};
            struct rgb edge = {255, 240, 204};
            struct rgb color = mix(center, edge, smooth(0.5f, 1.1f, r));
            float lens = 1 - smooth(0.86f, 1.06f, r);
            float around = 0.6f * powf(fmaxf(0, 1 - d), 1.6f);
            put_pixel(&pixels[(py * FLASH_SIZE + px) * 4], color,
                      fmaxf(lens, around));
        }
    }

    return create_texture(renderer, pixels, FLASH_SIZE, FLASH_SIZE);
}
