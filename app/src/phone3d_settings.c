#include "phone3d_settings.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "icon.h"
#include "phone3d_model.h"
#include "util/env.h"
#include "util/file.h"
#include "util/log.h"

#define SETTINGS_FILENAME "settings.txt"

const char *const sc_phone3d_toggle_names[SC_PHONE3D_TOGGLE_COUNT] = {
    [SC_PHONE3D_TOGGLE_FRAME] = "Phone in screenshots",
    [SC_PHONE3D_TOGGLE_CLIPBOARD] = "Copy screenshots",
    [SC_PHONE3D_TOGGLE_SOUND] = "Record sound",
    [SC_PHONE3D_TOGGLE_ON_TOP] = "Always on top",
    [SC_PHONE3D_TOGGLE_FRONT_CAMERA] = "Front camera hole",
    [SC_PHONE3D_TOGGLE_SCREEN_OFF] = "Device screen off",
};

// identifiers in the file, NULL for what is not saved
static const char *const TOGGLE_IDS[SC_PHONE3D_TOGGLE_COUNT] = {
    [SC_PHONE3D_TOGGLE_FRAME] = "screenshot-frame",
    [SC_PHONE3D_TOGGLE_CLIPBOARD] = "screenshot-copy",
    [SC_PHONE3D_TOGGLE_SOUND] = "record-sound",
    [SC_PHONE3D_TOGGLE_ON_TOP] = "always-on-top",
    [SC_PHONE3D_TOGGLE_FRONT_CAMERA] = "front-camera",
    [SC_PHONE3D_TOGGLE_SCREEN_OFF] = NULL,
};

static bool
is_image_name(const char *name) {
    static const char *const extensions[] = {".png", ".jpg", ".jpeg", ".webp"};
    const char *dot = strrchr(name, '.');
    if (!dot || name[0] == '.') {
        return false;
    }
    for (unsigned i = 0; i < ARRAY_LEN(extensions); ++i) {
        if (!SDL_strcasecmp(dot, extensions[i])) {
            return true;
        }
    }
    return false;
}

static int
compare_names(const void *a, const void *b) {
    return SDL_strcasecmp(*(char *const *) a, *(char *const *) b);
}

static void
free_skins(struct sc_phone3d_settings *settings) {
    for (int i = 0; i < settings->skin_count; ++i) {
        free(settings->skins[i]);
    }
    free(settings->skins);
    settings->skins = NULL;
    settings->skin_count = 0;
}

static int
find_skin(const struct sc_phone3d_settings *settings, const char *name) {
    for (int i = 0; i < settings->skin_count; ++i) {
        if (!strcmp(settings->skins[i], name)) {
            return i;
        }
    }
    return -1;
}

// list the images of the library, keeping the selected one
static void
scan_skins(struct sc_phone3d_settings *settings) {
    char *selected = NULL;
    if (settings->skin >= 0) {
        selected = strdup(settings->skins[settings->skin]);
    }

    free_skins(settings);
    settings->skin = -1;

    int count = 0;
    char **names = settings->skins_dir
                 ? SDL_GlobDirectory(settings->skins_dir, NULL, 0, &count)
                 : NULL;
    if (names && count > 0) {
        settings->skins = malloc(count * sizeof(*settings->skins));
        if (!settings->skins) {
            LOG_OOM();
        }
    }
    for (int i = 0; settings->skins && i < count; ++i) {
        if (is_image_name(names[i])) {
            char *name = strdup(names[i]);
            if (name) {
                settings->skins[settings->skin_count++] = name;
            }
        }
    }
    SDL_free(names);
    if (settings->skin_count) {
        qsort(settings->skins, settings->skin_count, sizeof(*settings->skins),
              compare_names);
    }

    if (selected) {
        settings->skin = find_skin(settings, selected);
        free(selected);
    }
}

static void
init_directories(struct sc_phone3d_settings *settings) {
    char *dir = sc_get_env("WRAPPY_PHONE3D_DIR");
    if (!dir) {
        char *pref = SDL_GetPrefPath("wrappy", "phone-3d");
        if (!pref) {
            LOGW("Could not get the preferences directory: %s", SDL_GetError());
            return;
        }
        // remove the trailing separator
        size_t len = strlen(pref);
        if (len && (pref[len - 1] == '/' || pref[len - 1] == '\\')) {
            pref[len - 1] = '\0';
        }
        dir = strdup(pref);
        SDL_free(pref);
        if (!dir) {
            LOG_OOM();
            return;
        }
    }

    char *skins_dir = sc_file_build_path(dir, "skins");
    if (!skins_dir || !SDL_CreateDirectory(skins_dir)) {
        LOGW("Could not create the skins directory: %s", SDL_GetError());
        free(skins_dir);
        free(dir);
        return;
    }

    settings->dir = dir;
    settings->skins_dir = skins_dir;
}

static void
init_captures_dir(struct sc_phone3d_settings *settings) {
    // owned by SDL, with a trailing separator
    const char *pictures = SDL_GetUserFolder(SDL_FOLDER_PICTURES);
    if (!pictures) {
        pictures = SDL_GetUserFolder(SDL_FOLDER_HOME);
    }
    char *dir;
    if (!pictures || SDL_asprintf(&dir, "%sWrappy", pictures) < 0) {
        LOGW("Could not find where to write captures: %s", SDL_GetError());
        return;
    }
    settings->captures_dir = strdup(dir);
    if (!settings->captures_dir) {
        LOG_OOM();
    }
    SDL_free(dir);
}

static void
load_toggle(struct sc_phone3d_settings *settings, const char *id,
            const char *value) {
    for (int i = 0; i < SC_PHONE3D_TOGGLE_COUNT; ++i) {
        if (TOGGLE_IDS[i] && !strcmp(id, TOGGLE_IDS[i])) {
            settings->toggles[i] = strcmp(value, "0") != 0;
        }
    }
}

// the index of a name, or -1
static int
find_name(const char *const *names, int count, const char *name) {
    for (int i = 0; i < count; ++i) {
        if (!strcmp(names[i], name)) {
            return i;
        }
    }
    return -1;
}

// return false if this is not a setting of the showcase
static bool
load_showcase(struct sc_showcase_config *config, const char *id,
              const char *value) {
    if (!strcmp(id, "showcase-shape")) {
        int shape = find_name(sc_showcase_shape_names, SC_SHOWCASE_SHAPE_COUNT,
                              value);
        if (shape >= 0) {
            config->shape = shape;
        }
    } else if (!strcmp(id, "showcase-motion")) {
        int motion = find_name(sc_showcase_motion_names,
                               SC_SHOWCASE_MOTION_COUNT, value);
        if (motion >= 0) {
            config->motion = motion;
        }
    } else if (!strcmp(id, "showcase-background")) {
        for (int i = 0; i < SC_SHOWCASE_BACKGROUND_COUNT; ++i) {
            if (!strcmp(sc_showcase_backgrounds[i].id, value)) {
                config->background = i;
            }
        }
    } else if (!strcmp(id, "showcase-taps")) {
        config->taps = strcmp(value, "0") != 0;
    } else {
        return false;
    }
    return true;
}

static void
load(struct sc_phone3d_settings *settings) {
    char *path = sc_file_build_path(settings->dir, SETTINGS_FILENAME);
    if (!path) {
        return;
    }

    FILE *file = fopen(path, "r");
    free(path);
    if (!file) {
        return; // nothing saved yet
    }

    char line[1024];
    while (fgets(line, sizeof(line), file)) {
        line[strcspn(line, "\r\n")] = '\0';
        char *value = strchr(line, '=');
        if (!value) {
            continue;
        }
        *value++ = '\0';

        if (!strcmp(line, "model")) {
            int model = sc_phone3d_model_find(value);
            if (model >= 0) {
                settings->model = model;
            }
        } else if (!strncmp(line, "color.", 6)) {
            int model = sc_phone3d_model_find(line + 6);
            if (model >= 0) {
                int color =
                    sc_phone3d_color_find(&sc_phone3d_models[model], value);
                if (color >= 0) {
                    settings->colors[model] = color;
                }
            }
        } else if (!strcmp(line, "skin")) {
            settings->skin = find_skin(settings, value);
        } else if (!strcmp(line, "buttons")) {
            settings->buttons = strcmp(value, "0") != 0;
        } else if (!strcmp(line, "captures")) {
            sc_phone3d_settings_set_captures_dir(settings, value);
        } else if (!load_showcase(&settings->showcase, line, value)) {
            load_toggle(settings, line, value);
        }
    }

    fclose(file);
}

void
sc_phone3d_settings_init(struct sc_phone3d_settings *settings) {
    settings->dir = NULL;
    settings->skins_dir = NULL;
    settings->skins = NULL;
    settings->skin_count = 0;
    settings->model = 0;
    memset(settings->colors, 0, sizeof(settings->colors));
    settings->skin = -1;
    settings->buttons = true;
    settings->toggles[SC_PHONE3D_TOGGLE_FRAME] = true;
    settings->toggles[SC_PHONE3D_TOGGLE_CLIPBOARD] = true;
    settings->toggles[SC_PHONE3D_TOGGLE_SOUND] = true;
    settings->toggles[SC_PHONE3D_TOGGLE_ON_TOP] = false;
    settings->toggles[SC_PHONE3D_TOGGLE_FRONT_CAMERA] = true;
    settings->toggles[SC_PHONE3D_TOGGLE_SCREEN_OFF] = false;
    settings->showcase.shape = SC_SHOWCASE_SHAPE_TALL;
    settings->showcase.motion = SC_SHOWCASE_MOTION_SWAY;
    settings->showcase.background = 0;
    settings->showcase.taps = true;
    settings->captures_dir = NULL;

    init_captures_dir(settings);
    init_directories(settings);
    if (settings->dir) {
        scan_skins(settings);
        load(settings);
    }
}

void
sc_phone3d_settings_destroy(struct sc_phone3d_settings *settings) {
    free_skins(settings);
    free(settings->captures_dir);
    free(settings->skins_dir);
    free(settings->dir);
}

void
sc_phone3d_settings_save(const struct sc_phone3d_settings *settings) {
    if (!settings->dir) {
        return;
    }

    char *path = sc_file_build_path(settings->dir, SETTINGS_FILENAME);
    if (!path) {
        return;
    }

    FILE *file = fopen(path, "w");
    if (!file) {
        LOGW("Could not save the settings: %s", path);
        free(path);
        return;
    }
    free(path);

    fprintf(file, "model=%s\n", sc_phone3d_models[settings->model].id);
    for (int i = 0; i < SC_PHONE3D_MODEL_COUNT; ++i) {
        const struct sc_phone3d_model *model = &sc_phone3d_models[i];
        fprintf(file, "color.%s=%s\n", model->id,
                model->colors[settings->colors[i]].id);
    }
    if (settings->skin >= 0) {
        fprintf(file, "skin=%s\n", settings->skins[settings->skin]);
    }
    fprintf(file, "buttons=%d\n", settings->buttons);
    for (int i = 0; i < SC_PHONE3D_TOGGLE_COUNT; ++i) {
        if (TOGGLE_IDS[i]) {
            fprintf(file, "%s=%d\n", TOGGLE_IDS[i], settings->toggles[i]);
        }
    }
    const struct sc_showcase_config *showcase = &settings->showcase;
    fprintf(file, "showcase-shape=%s\n",
            sc_showcase_shape_names[showcase->shape]);
    fprintf(file, "showcase-motion=%s\n",
            sc_showcase_motion_names[showcase->motion]);
    fprintf(file, "showcase-background=%s\n",
            sc_showcase_backgrounds[showcase->background].id);
    fprintf(file, "showcase-taps=%d\n", showcase->taps);
    if (settings->captures_dir) {
        fprintf(file, "captures=%s\n", settings->captures_dir);
    }
    fclose(file);
}

bool
sc_phone3d_settings_set_captures_dir(struct sc_phone3d_settings *settings,
                                     const char *dir) {
    char *copy = strdup(dir);
    if (!copy) {
        LOG_OOM();
        return false;
    }
    free(settings->captures_dir);
    settings->captures_dir = copy;
    return true;
}

// the file name of a path
static const char *
get_name(const char *path) {
    const char *name = path;
    for (const char *p = path; *p; ++p) {
        if (*p == '/' || *p == SC_PATH_SEPARATOR) {
            name = p + 1;
        }
    }
    return name;
}

int
sc_phone3d_settings_add_skin(struct sc_phone3d_settings *settings,
                             const char *path) {
    if (!settings->skins_dir) {
        return -1;
    }

    const char *name = get_name(path);
    if (!is_image_name(name)) {
        LOGW("Not a PNG, JPEG or WebP image: %s", path);
        return -1;
    }

    // do not add to the library what cannot be displayed
    SDL_Surface *image = sc_icon_load_image(path);
    if (!image) {
        return -1;
    }
    SDL_DestroySurface(image);

    char *target = sc_file_build_path(settings->skins_dir, name);
    if (!target) {
        return -1;
    }

    // an image chosen from the library itself is already there
    bool ok = !strcmp(path, target) || SDL_CopyFile(path, target);
    free(target);
    if (!ok) {
        LOGW("Could not copy the skin: %s", SDL_GetError());
        return -1;
    }

    scan_skins(settings);
    return find_skin(settings, name);
}

SDL_Surface *
sc_phone3d_settings_load_skin(const struct sc_phone3d_settings *settings,
                              int index) {
    assert(index >= 0 && index < settings->skin_count);
    char *path =
        sc_file_build_path(settings->skins_dir, settings->skins[index]);
    if (!path) {
        return NULL;
    }

    SDL_Surface *image = sc_icon_load_image(path);
    if (!image) {
        LOGW("Could not load the phone skin: %s", path);
    }
    free(path);
    return image;
}
