#include "common.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "phone3d_capture.h"

static void test_unpremultiply(void) {
    SDL_Surface *image = SDL_CreateSurface(3, 1, SDL_PIXELFORMAT_RGBA32);
    assert(image);
    static const uint8_t in[] = {
        0, 0, 0, 0, // transparent
        128, 64, 0, 128, // half transparent
        10, 20, 30, 255, // opaque
    };
    memcpy(image->pixels, in, sizeof(in));
    sc_phone3d_capture_unpremultiply(image);

    static const uint8_t out[] = {
        0, 0, 0, 0,
        255, 128, 0, 128,
        10, 20, 30, 255,
    };
    assert(!memcmp(image->pixels, out, sizeof(out)));
    SDL_DestroySurface(image);
}

static void test_save_does_not_overwrite(void) {
    // in the build directory
    const char *dir = "test_captures";
    char *paths[3];
    SDL_Surface *image = SDL_CreateSurface(4, 2, SDL_PIXELFORMAT_RGBA32);
    assert(image);
    for (int i = 0; i < 3; ++i) {
        paths[i] = sc_phone3d_capture_get_path(dir, "Screenshot", "png");
        assert(paths[i]);
        assert(!SDL_GetPathInfo(paths[i], NULL));
        assert(sc_phone3d_capture_save(image, paths[i], false));
    }
    SDL_DestroySurface(image);

    for (int i = 0; i < 3; ++i) {
        SDL_Surface *saved = SDL_LoadPNG(paths[i]);
        assert(saved);
        assert(saved->w == 4 && saved->h == 2);
        SDL_DestroySurface(saved);
        SDL_RemovePath(paths[i]);
        free(paths[i]);
    }
    SDL_RemovePath(dir);
}

int main(int argc, char *argv[]) {
    (void) argc;
    (void) argv;

    test_unpremultiply();
    test_save_does_not_overwrite();
    return 0;
}
