#include "common.h"

#include <assert.h>
#include <SDL3/SDL.h>

#include "phone3d.h"

static const struct sc_size CONTENT = {1080, 2400};
static const struct sc_size VIEWPORT = {400, 800};

// the brightness of the 3x3 pixels at the center of the cutout of the front
// camera (the software renderer leaves thin lines between the triangles)
static int
render_cutout(struct sc_phone3d *phone, SDL_Renderer *renderer,
              SDL_Texture *texture, bool front_camera) {
    phone->front_camera = front_camera;
    struct sc_size frame_size = {texture->w, texture->h};
    sc_phone3d_render(phone, renderer, texture, &frame_size, SC_ORIENTATION_0);

    // the content is at the center of the phone
    const struct sc_phone3d_model *model = phone->model;
    float v = 0.5f + (model->cutout_top - model->half_height)
                   / phone->content_height;
    float x;
    float y;
    sc_phone3d_project(phone, 0.5f, v, &x, &y);

    SDL_Surface *pixels = SDL_RenderReadPixels(renderer, NULL);
    assert(pixels);
    int sum = 0;
    for (int i = 0; i < 9; ++i) {
        Uint8 r, g, b, a;
        bool ok = SDL_ReadSurfacePixel(pixels, (int) x + i % 3 - 1,
                                       (int) y + i / 3 - 1, &r, &g, &b, &a);
        assert(ok);
        sum += g;
    }
    SDL_DestroySurface(pixels);
    return sum / 9;
}

static void test_front_camera(const struct sc_phone3d_model *model) {
    SDL_Surface *canvas = SDL_CreateSurface(VIEWPORT.width, VIEWPORT.height,
                                            SDL_PIXELFORMAT_RGBA32);
    assert(canvas);
    SDL_Renderer *renderer = SDL_CreateSoftwareRenderer(canvas);
    assert(renderer);
    SDL_Surface *image = SDL_CreateSurface(9, 20, SDL_PIXELFORMAT_RGBA32);
    assert(image);
    SDL_FillSurfaceRect(image, NULL, SDL_MapSurfaceRGB(image, 255, 255, 255));
    SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer, image);
    assert(texture);
    SDL_DestroySurface(image);

    struct sc_phone3d phone;
    sc_phone3d_init(&phone);
    assert(phone.front_camera);
    sc_phone3d_set_model(&phone, model);
    sc_phone3d_layout(&phone, VIEWPORT, CONTENT);
    assert(render_cutout(&phone, renderer, texture, true) < 110);
    assert(render_cutout(&phone, renderer, texture, false) > 110);

    sc_phone3d_destroy(&phone);
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(canvas);
}

int main(int argc, char *argv[]) {
    (void) argc;
    (void) argv;

    for (int i = 0; i < SC_PHONE3D_MODEL_COUNT; ++i) {
        test_front_camera(&sc_phone3d_models[i]);
    }

    return 0;
}
