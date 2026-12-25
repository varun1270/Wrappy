#include "PhoneBridge.h"

// included, and not only linked, to know where the flash is drawn
#include "phone3d.c"

#define GLOW_SIZE 256
// in millimeters
#define GLARE_RADIUS 42
#define BEAM_LENGTH 60

struct link_phone3d {
    struct sc_phone3d phone;
    SDL_Renderer *renderer;
    SDL_Texture *target;
    SDL_Texture *screen;
    SDL_Texture *glare;
    SDL_Texture *beam;
    float glare_exposure; // the one of the texture
};

bool
link_phone3d_init(void) {
    // the application exists already, SDL must only draw
    SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
    return SDL_Init(SDL_INIT_VIDEO);
}

static int
find_model(const char *id) {
    int model = sc_phone3d_model_find(id);
    return model >= 0 ? model : 0;
}

float
link_phone3d_get_screen_ratio(const char *id) {
    const struct sc_phone3d_model *model = &sc_phone3d_models[find_model(id)];
    return model->display_height / model->display_width;
}

// How much of the flash is not hidden by what protrudes from the back, from 0 to
// 1, when it is seen from this direction (in model coordinates)
static float
get_flash_visibility(const struct sc_phone3d_model *model, struct vec3 view) {
    // round parts: left, top, radius, and height above the flash
    float parts[12][4];
    int count = 0;
#define ADD_PART(LEFT, TOP, RADIUS, HEIGHT) do { \
        float part[] = {LEFT, TOP, RADIUS, HEIGHT}; \
        memcpy(parts[count++], part, sizeof(part)); \
    } while (0)
    float radius = 2;
    const struct sc_phone3d_disc *disc = sc_phone3d_backs_get_disc(model);
    switch (model->style) {
        case SC_PHONE3D_STYLE_GALAXY:
            for (int i = 0; i < 5; ++i) {
                float top = ISLAND_TOP + (i - 2) * 0.5f
                          * (ISLAND_HALF_HEIGHT - ISLAND_HALF_WIDTH);
                ADD_PART(ISLAND_LEFT, top, ISLAND_HALF_WIDTH, ISLAND_HEIGHT);
            }
            for (int i = 0; i < 3; ++i) {
                ADD_PART(ISLAND_LEFT, LENS_TOPS[i], LENS_RADIUS,
                         ISLAND_HEIGHT + LENS_HEIGHT);
            }
            for (int i = 0; i < 2; ++i) {
                ADD_PART(SIDE_LENS_LEFT, LENS_TOPS[i], SIDE_LENS_RADIUS,
                         SIDE_LENS_HEIGHT);
            }
            break;
        case SC_PHONE3D_STYLE_IPHONE:
            ADD_PART(14.37f, 14.37f, PLATEAU_LENS_RADIUS, PLATEAU_LENS_HEIGHT);
            ADD_PART(14.37f, 33.61f, PLATEAU_LENS_RADIUS, PLATEAU_LENS_HEIGHT);
            ADD_PART(32.36f, 23.99f, PLATEAU_LENS_RADIUS, PLATEAU_LENS_HEIGHT);
            break;
        case SC_PHONE3D_STYLE_NOTHING:
            ADD_PART(10.4f, 17.5f, 6.7f, model->protrusion);
            ADD_PART(14.95f, 38.6f, 7.3f, model->protrusion);
            ADD_PART(37.75f, 38.6f, 7.3f, model->protrusion);
            break;
        case SC_PHONE3D_STYLE_VIVO:
        case SC_PHONE3D_STYLE_OPPO:
            ADD_PART(disc->left, disc->top, disc->radius, model->protrusion);
            break;
        default:
            // nothing is higher than the flash
            break;
    }
#undef ADD_PART

    struct vec3 flash = get_flash_position(model);
    float left = model->half_width - flash.x;
    float top = flash.y + model->half_height;
    float up = fmaxf(0.001f, -view.z);
    float visible = 1;
    for (int i = 0; i < count; ++i) {
        // where the light goes over the back until it is higher than the part
        float dx = -view.x / up * parts[i][3];
        float dy = view.y / up * parts[i][3];
        float x = parts[i][0] - left;
        float y = parts[i][1] - top;
        float length = dx * dx + dy * dy;
        float t = length > 0 ? (x * dx + y * dy) / length : 0;
        t = fminf(1, fmaxf(0, t));
        float gap = hypotf(x - t * dx, y - t * dy) - parts[i][2];
        visible = fminf(visible, smoothstep(-radius, radius, gap));
    }
    return visible;
}

// a number from 0 to 1 which looks random
static float
get_noise(int x, int y) {
    uint32_t h = x * 374761393u + y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h ^ (h >> 16)) & 0xFFFF) / 65535.f;
}

// smooth noise around a circle, with this number of values
static float
get_ray_noise(float turn, int count, int seed) {
    float at = turn * count;
    int i = at;
    float t = smoothstep(0, 1, at - i);
    return (1 - t) * get_noise(i % count, seed)
         + t * get_noise((i + 1) % count, seed);
}

static SDL_Texture *
create_light_texture(SDL_Renderer *renderer, const uint8_t *pixels) {
    SDL_Texture *texture =
        SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                          SDL_TEXTUREACCESS_STATIC, GLOW_SIZE, GLOW_SIZE);
    if (texture) {
        SDL_UpdateTexture(texture, NULL, pixels, 4 * GLOW_SIZE);
        SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
    }
    return texture;
}

// Write what a camera gets from this quantity of warm light, with premultiplied
// alpha: it saturates to white, as each color can not be brighter than 1
static void
expose(uint8_t *pixel, float light, float noise) {
    static const float warm[] = {1, 0.86f, 0.62f, 1};
    for (int i = 0; i < 4; ++i) {
        // the noise avoids visible steps in the dark parts
        pixel[i] = 255 * (1 - expf(-light * warm[i])) + noise;
    }
}

// The glare of the flash in the eye or in a camera: its light falls with the
// square of the distance, with thin irregular rays
static void
update_glare(struct link_phone3d *phone, float exposure) {
    static float light[GLOW_SIZE * GLOW_SIZE];
    static uint8_t pixels[GLOW_SIZE * GLOW_SIZE * 4];
    if (phone->glare && phone->glare_exposure == exposure) {
        return;
    }
    bool first = !light[GLOW_SIZE * GLOW_SIZE / 2 + GLOW_SIZE / 2];
    for (int y = 0; y < GLOW_SIZE; ++y) {
        for (int x = 0; x < GLOW_SIZE; ++x) {
            int i = y * GLOW_SIZE + x;
            if (first) {
                float dx = 2 * (x + 0.5f) / GLOW_SIZE - 1;
                float dy = 2 * (y + 0.5f) / GLOW_SIZE - 1;
                float d = hypotf(dx, dy);
                float r = d * GLARE_RADIUS;
                float turn = fminf(0.9999f, atan2f(dy, dx) / (2 * PI) + 0.5f);
                float rays = 0.5f * get_ray_noise(turn, 23, 1)
                           + 0.5f * get_ray_noise(turn, 71, 2);
                rays = 1 + 1.5f * smoothstep(2, 9, r) * (rays - 0.5f);
                float end = fmaxf(0, 1 - d * d);
                light[i] = (7 * bump(r, 1.7f) + 7 / (3 + r * r) * rays
                            + 0.10f * bump(r, 15)) * end * end;
            }
            expose(&pixels[4 * i], exposure * light[i], get_noise(x, y));
        }
    }
    if (!phone->glare) {
        phone->glare = create_light_texture(phone->renderer, pixels);
    } else {
        SDL_UpdateTexture(phone->glare, NULL, pixels, 4 * GLOW_SIZE);
    }
    phone->glare_exposure = exposure;
}

// The beam in the air, seen from the side: it starts at the middle of the top of
// the texture, and goes down
static SDL_Texture *
create_beam(SDL_Renderer *renderer) {
    static uint8_t pixels[GLOW_SIZE * GLOW_SIZE * 4];
    for (int y = 0; y < GLOW_SIZE; ++y) {
        for (int x = 0; x < GLOW_SIZE; ++x) {
            float across = (2 * (x + 0.5f) / GLOW_SIZE - 1) * BEAM_LENGTH;
            float along = (y + 0.5f) / GLOW_SIZE * BEAM_LENGTH;
            float r = hypotf(across, along);
            float angle = atan2f(fabsf(across), along);
            float d = fminf(1, r / BEAM_LENGTH);
            float end = (1 - d) * (1 - d);
            float light = 3.4f / (5 + r) * bump(angle, 0.62f)
                        + 5 / (4 + r * r) * cosf(angle);
            expose(&pixels[4 * (y * GLOW_SIZE + x)], light * end,
                   get_noise(x, y));
        }
    }
    return create_light_texture(renderer, pixels);
}

// Draw a texture of light, whose middle of the top is at start, and whose bottom
// is at start + along
static void
draw_light_texture(struct link_phone3d *phone, SDL_Texture *texture,
                   SDL_FPoint start, SDL_FPoint across, SDL_FPoint along,
                   float strength, SDL_BlendMode mode) {
    SDL_FColor color = {strength, strength, strength, strength};
    SDL_Vertex v[4];
    for (int i = 0; i < 4; ++i) {
        int s = i & 1 ? 1 : -1;
        int t = i & 2 ? 1 : 0;
        v[i] = vertex(start.x + s * across.x + t * along.x,
                      start.y + s * across.y + t * along.y, color);
        v[i].tex_coord.x = i & 1 ? 1 : 0;
        v[i].tex_coord.y = t;
    }
    static const int indices[] = {0, 1, 2, 2, 1, 3};
    SDL_SetTextureBlendMode(texture, mode);
    SDL_RenderGeometry(phone->renderer, texture, v, 4, indices, 6);
}

// Called by sc_phone3d_render(), over the phone
//
// The lit flash itself is drawn with the back. This is its glare for who looks
// at it, and its beam for who is beside it.
static void
draw_light(void *userdata, SDL_Renderer *renderer) {
    struct link_phone3d *phone = userdata;
    float lit = phone->phone.flash_light;
    if (!lit) {
        return;
    }

    const struct sc_phone3d_model *model = &phone->phone.painted;
    struct camera camera = get_camera(&phone->phone);
    struct vec3 flash = get_flash_position(model);
    struct vec3 normal = to_world(&camera, vec3(0, 0, -1));
    struct vec3 view = normalize(sub(camera.eye, to_world(&camera, flash)));
    float facing = dot(normal, view); // the cosine of the angle
    SDL_FPoint center = project(&camera, flash);
    float scale = camera.focal / CAMERA_DISTANCE;

    // behind what is already there, so it is never over the phone
    float side = hypotf(normal.x, normal.y);
    float strength = 1.4f * lit * side * side * smoothstep(-0.5f, 0.1f, facing);
    if (!phone->beam) {
        phone->beam = create_beam(renderer);
    }
    if (strength > 0 && phone->beam) {
        float size = BEAM_LENGTH * scale;
        SDL_FPoint across = {-normal.y / side * size, normal.x / side * size};
        SDL_FPoint along = {normal.x * size, normal.y * size};
        SDL_BlendMode behind = SDL_ComposeCustomBlendMode(
            SDL_BLENDFACTOR_ONE_MINUS_DST_ALPHA, SDL_BLENDFACTOR_ONE,
            SDL_BLENDOPERATION_ADD, SDL_BLENDFACTOR_ONE_MINUS_DST_ALPHA,
            SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD);
        draw_light_texture(phone, phone->beam, center, across, along, strength,
                           behind);
    }

    if (facing > 0) {
        float exposure = lit * facing * facing
                       * get_flash_visibility(model, to_model(&camera, view));
        update_glare(phone, exposure);
        if (exposure > 0.001f && phone->glare) {
            float size = GLARE_RADIUS * scale;
            SDL_FPoint start = {center.x, center.y - size};
            SDL_FPoint across = {size, 0};
            SDL_FPoint along = {0, 2 * size};
            draw_light_texture(phone, phone->glare, start, across, along, 1,
                               SDL_BLENDMODE_BLEND_PREMULTIPLIED);
        }
    }
}

struct link_phone3d *
link_phone3d_create(void) {
    struct link_phone3d *phone = SDL_calloc(1, sizeof(*phone));
    if (!phone) {
        return NULL;
    }
    phone->renderer = SDL_CreateGPURenderer(NULL, NULL);
    if (!phone->renderer) {
        LOGE("Could not draw the 3D phone: %s", SDL_GetError());
        SDL_free(phone);
        return NULL;
    }
    sc_phone3d_init(&phone->phone);
    phone->phone.overlay = draw_light;
    phone->phone.overlay_userdata = phone;
    return phone;
}

void
link_phone3d_destroy(struct link_phone3d *phone) {
    sc_phone3d_destroy(&phone->phone);
    SDL_DestroyTexture(phone->glare);
    SDL_DestroyTexture(phone->beam);
    SDL_DestroyTexture(phone->screen);
    SDL_DestroyTexture(phone->target);
    SDL_DestroyRenderer(phone->renderer);
    SDL_free(phone);
}

void
link_phone3d_set_model(struct link_phone3d *phone, const char *model,
                       const char *color) {
    const struct sc_phone3d_model *found = &sc_phone3d_models[find_model(model)];
    int index = sc_phone3d_color_find(found, color);
    sc_phone3d_set_model(&phone->phone, found);
    sc_phone3d_set_color(&phone->phone, index >= 0 ? index : 0);
}

void
link_phone3d_set_skin(struct link_phone3d *phone, const uint8_t *pixels,
                      int width, int height) {
    SDL_Surface *image = NULL;
    if (pixels) {
        image = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32);
        for (int y = 0; image && y < height; ++y) {
            memcpy((uint8_t *) image->pixels + y * image->pitch,
                   pixels + y * width * 4, width * 4);
        }
    }
    sc_phone3d_set_skin(&phone->phone, image);
}

void
link_phone3d_set_screen(struct link_phone3d *phone, const uint8_t *pixels,
                        int width, int height) {
    SDL_Texture *screen = phone->screen;
    if (!screen || screen->w != width || screen->h != height) {
        SDL_DestroyTexture(screen);
        screen = SDL_CreateTexture(phone->renderer, SDL_PIXELFORMAT_RGBA32,
                                   SDL_TEXTUREACCESS_STATIC, width, height);
        phone->screen = screen;
    }
    if (screen) {
        SDL_SetTextureBlendMode(screen, SDL_BLENDMODE_NONE);
        SDL_SetTextureScaleMode(screen, SDL_SCALEMODE_LINEAR);
        SDL_UpdateTexture(screen, NULL, pixels, 4 * width);
    }
}

bool
link_phone3d_draw(struct link_phone3d *phone, int width, int height, int margin,
                  float yaw, float pitch, float roll, bool local_pitch, float light, uint8_t *pixels) {
    SDL_Renderer *renderer = phone->renderer;
    SDL_Texture *target = phone->target;
    if (!target || target->w != width || target->h != height) {
        SDL_SetRenderTarget(renderer, NULL);
        SDL_DestroyTexture(target);
        target = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                                   SDL_TEXTUREACCESS_TARGET, width, height);
        phone->target = target;
    }
    if (!target || !SDL_SetRenderTarget(renderer, target)) {
        LOGE("Could not draw the 3D phone: %s", SDL_GetError());
        return false;
    }

    struct sc_size viewport = {width - 2 * margin, height - 2 * margin};
    struct sc_size content = {1000, 2000};
    if (phone->screen) {
        content.width = phone->screen->w;
        content.height = phone->screen->h;
    }
    sc_phone3d_layout(&phone->phone, viewport, content);
    phone->phone.center_x += margin;
    phone->phone.center_y += margin;
    phone->phone.render_margin = margin;
    phone->phone.yaw = yaw;
    phone->phone.pitch = pitch;
    phone->phone.roll = roll;
    phone->phone.local_pitch = local_pitch;
    phone->phone.flash_light = light;

    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
    SDL_RenderClear(renderer);
    sc_phone3d_render(&phone->phone, renderer, phone->screen,
                      phone->screen ? &content : NULL, SC_ORIENTATION_0);

    SDL_Surface *picture = SDL_RenderReadPixels(renderer, NULL);
    bool ok = picture && SDL_ConvertPixels(width, height, picture->format,
                                           picture->pixels, picture->pitch,
                                           SDL_PIXELFORMAT_RGBA32, pixels,
                                           4 * width);
    SDL_DestroySurface(picture);
    return ok;
}
