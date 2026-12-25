#ifndef SC_PHONE3D_SETTINGS_H
#define SC_PHONE3D_SETTINGS_H

#include "common.h"

#include <stdbool.h>
#include <SDL3/SDL.h>

#include "phone3d_model.h"
#include "showcase.h"

// The choices made from the menu or the buttons of the 3D phone, remembered from
// one execution to the next, along with a library of skin images
//
// The screenshots and the recordings are written to captures_dir, by default in
// the pictures of the user.
//
// They are stored in the user preferences directory, or in WRAPPY_PHONE3D_DIR
// if this environment variable is set.

enum sc_phone3d_toggle {
    SC_PHONE3D_TOGGLE_FRAME, // take screenshots of the whole phone
    SC_PHONE3D_TOGGLE_CLIPBOARD, // also copy the screenshots
    SC_PHONE3D_TOGGLE_SOUND, // record the sound
    SC_PHONE3D_TOGGLE_ON_TOP, // keep the window above the others
    SC_PHONE3D_TOGGLE_FRONT_CAMERA, // draw the front camera over the screen
    SC_PHONE3D_TOGGLE_SCREEN_OFF, // turn the device screen off (not saved)
    SC_PHONE3D_TOGGLE_COUNT,
};

extern const char *const sc_phone3d_toggle_names[SC_PHONE3D_TOGGLE_COUNT];

struct sc_phone3d_settings {
    char *dir; // NULL if the settings cannot be saved
    char *skins_dir;

    char **skins; // file names in skins_dir, sorted
    int skin_count;

    int model; // index in sc_phone3d_models
    int colors[SC_PHONE3D_MODEL_COUNT]; // the one chosen for each model
    int skin; // index in skins, or -1 for none
    bool buttons; // show the buttons beside the phone
    bool toggles[SC_PHONE3D_TOGGLE_COUNT];
    struct sc_showcase_config showcase;
    char *captures_dir; // NULL if there is nowhere to write to
};

// Load the saved settings (never fails, the defaults are used on error)
void
sc_phone3d_settings_init(struct sc_phone3d_settings *settings);

void
sc_phone3d_settings_destroy(struct sc_phone3d_settings *settings);

void
sc_phone3d_settings_save(const struct sc_phone3d_settings *settings);

// Write the next screenshots and recordings to another directory
bool
sc_phone3d_settings_set_captures_dir(struct sc_phone3d_settings *settings,
                                     const char *dir);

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
