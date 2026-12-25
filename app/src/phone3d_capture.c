#include "phone3d_capture.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "util/file.h"
#include "util/log.h"

char *
sc_phone3d_capture_get_path(const char *dir, const char *prefix,
                            const char *extension) {
    if (!SDL_CreateDirectory(dir)) {
        LOGW("Could not create the directory %s: %s", dir, SDL_GetError());
        return NULL;
    }

    SDL_Time now;
    SDL_DateTime date;
    if (!SDL_GetCurrentTime(&now) || !SDL_TimeToDateTime(now, &date, true)) {
        LOGW("Could not get the date: %s", SDL_GetError());
        return NULL;
    }

    // several files may be created in the same second
    for (int i = 1; i < 100; ++i) {
        char suffix[8] = "";
        if (i > 1) {
            SDL_snprintf(suffix, sizeof(suffix), "-%d", i);
        }
        char name[128];
        SDL_snprintf(name, sizeof(name),
                     "%s-%04d-%02d-%02d-%02d%02d%02d%s%s%s", prefix, date.year,
                     date.month, date.day, date.hour, date.minute, date.second,
                     suffix, extension ? "." : "",
                     extension ? extension : "");

        char *path = sc_file_build_path(dir, name);
        if (!path || !SDL_GetPathInfo(path, NULL)) {
            return path;
        }
        free(path);
    }
    return NULL;
}

void
sc_phone3d_capture_unpremultiply(SDL_Surface *image) {
    assert(image->format == SDL_PIXELFORMAT_RGBA32);
    for (int y = 0; y < image->h; ++y) {
        uint8_t *p = (uint8_t *) image->pixels + y * image->pitch;
        for (int x = 0; x < image->w; ++x, p += 4) {
            unsigned a = p[3];
            if (a == 0 || a == 255) {
                continue;
            }
            for (int i = 0; i < 3; ++i) {
                unsigned c = (p[i] * 255 + a / 2) / a;
                p[i] = MIN(c, 255);
            }
        }
    }
}

struct clipboard_image {
    size_t size;
    uint8_t data[];
};

static const void *SDLCALL
get_clipboard_data(void *userdata, const char *mime_type, size_t *size) {
    (void) mime_type;
    struct clipboard_image *image = userdata;
    *size = image->size;
    return image->data;
}

static void SDLCALL
free_clipboard_data(void *userdata) {
    free(userdata);
}

static bool
copy_to_clipboard(const void *png, size_t size) {
    struct clipboard_image *image = malloc(sizeof(*image) + size);
    if (!image) {
        LOG_OOM();
        return false;
    }
    image->size = size;
    memcpy(image->data, png, size);

    const char *mime_types[] = {"image/png"};
    // SDL owns the image from now on, even on error
    if (!SDL_SetClipboardData(get_clipboard_data, free_clipboard_data, image,
                              mime_types, 1)) {
        LOGW("Could not copy the screenshot: %s", SDL_GetError());
        return false;
    }
    return true;
}

bool
sc_phone3d_capture_save(SDL_Surface *image, const char *path, bool clipboard) {
    SDL_IOStream *io = SDL_IOFromDynamicMem();
    if (!io) {
        LOGW("Could not encode the screenshot: %s", SDL_GetError());
        return false;
    }

    bool ok = SDL_SavePNG_IO(image, io, false);
    if (!ok) {
        LOGW("Could not encode the screenshot: %s", SDL_GetError());
        goto end;
    }

    size_t size = SDL_GetIOSize(io);
    const void *png =
        SDL_GetPointerProperty(SDL_GetIOProperties(io),
                               SDL_PROP_IOSTREAM_DYNAMIC_MEMORY_POINTER, NULL);
    assert(png);

    ok = SDL_SaveFile(path, png, size);
    if (!ok) {
        LOGW("Could not write %s: %s", path, SDL_GetError());
        goto end;
    }
    LOGI("Screenshot saved to %s", path);

    if (clipboard) {
        // the file is written anyway
        copy_to_clipboard(png, size);
    }

end:
    SDL_CloseIO(io);
    return ok;
}
