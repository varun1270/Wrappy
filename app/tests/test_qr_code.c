#include "common.h"

#include <assert.h>
#include <string.h>
#include <SDL3/SDL.h>

#include "qr_code.h"

static int
get_side(const char *text) {
    SDL_Surface *image = sc_qr_code_create(text);
    if (!image) {
        return 0;
    }
    assert(image->w == image->h);
    int side = image->w;
    SDL_DestroySurface(image);
    return side;
}

static bool
is_dark(const SDL_Surface *image, int x, int y) {
    const uint8_t *row = (const uint8_t *) image->pixels + y * image->pitch;
    return !row[4 * x];
}

static void test_sizes(void) {
    // 21 modules for the version 1, 4 more for each version, and the margins
    char text[SC_QR_CODE_MAX_LENGTH + 2];
    memset(text, 'a', sizeof(text));
    text[sizeof(text) - 1] = '\0';
    assert(!get_side(text));
    text[SC_QR_CODE_MAX_LENGTH] = '\0';
    assert(get_side(text) == 37 + 8);
    text[17] = '\0';
    assert(get_side(text) == 21 + 8);
    text[17] = 'a';
    text[18] = '\0';
    assert(get_side(text) == 25 + 8);
}

static void test_content(void) {
    SDL_Surface *image =
        sc_qr_code_create("WIFI:T:ADB;S:wrappy-0123abcd;P:0123456789;;");
    assert(image);
    // this image has been checked with a reader
    uint32_t hash = 2166136261u;
    for (int y = 0; y < image->h; ++y) {
        for (int x = 0; x < image->w; ++x) {
            hash = (hash ^ is_dark(image, x, y)) * 16777619u;
        }
    }
    SDL_DestroySurface(image);
    assert(hash == 0xb778c65cu);
}

int main(int argc, char *argv[]) {
    (void) argc;
    (void) argv;

    test_sizes();
    test_content();
    return 0;
}
