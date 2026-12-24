#ifndef SC_PHONE3D_SETTINGS_H
#define SC_PHONE3D_SETTINGS_H

#include "common.h"

#include <stdbool.h>
#include <SDL3/SDL.h>

#include "phone3d_model.h"

// The choices made from the menu or the buttons of the 3D phone, remembered from
// one execution to the next, along with a library of skin images
//
// They are stored in the user preferences directory, or in WRAPPY_PHONE3D_DIR
// if this environment variable is set.

struct sc_phone3d_settings {
    char *dir; // NULL if the settings cannot be saved
    char *skins_dir;

    char **skins; // file names in skins_dir, sorted
    int skin_count;

    int model; // index in sc_phone3d_models
    int colors[SC_PHONE3D_MODEL_COUNT]; // the one chosen for each model
    int skin; // index in skins, or -1 for none
    bool buttons; // show the buttons beside the phone
};

// Load the saved settings (never fails, the defaults are used on error)
void
sc_phone3d_settings_init(struct sc_phone3d_settings *settings);

void
sc_phone3d_settings_destroy(struct sc_phone3d_settings *settings);

void
sc_phone3d_settings_save(const struct sc_phone3d_settings *settings);

// Copy an image into the library (replacing one of the same name) and return
// its index, or -1 on error
//
// The selected skin is kept.
int
sc_phone3d_settings_add_skin(struct sc_phone3d_settings *settings,
                             const char *path);

// Load the image of a skin, or return NULL on error
SDL_Surface *
sc_phone3d_settings_load_skin(const struct sc_phone3d_settings *settings,
                              int index);

#endif
