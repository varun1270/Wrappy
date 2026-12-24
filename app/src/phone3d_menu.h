#ifndef SC_PHONE3D_MENU_H
#define SC_PHONE3D_MENU_H

#include "common.h"

#include <stdbool.h>
#include <SDL3/SDL.h>

#include "phone3d_model.h"
#include "phone3d_settings.h"
#include "phone3d_ui.h"

// The menu of the 3D phone, in the system tray (the menu bar on macOS)
//
// Each choice is pushed as an SC_EVENT_PHONE3D_ACTION event, to be decoded by
// sc_phone3d_menu_decode().

struct sc_phone3d_menu {
    SDL_Tray *tray; // NULL if there is no system tray
    SDL_TrayEntry *models[SC_PHONE3D_MODEL_COUNT];
    SDL_TrayMenu *colors;
    SDL_TrayMenu *skins;
    SDL_TrayEntry *buttons;
    SDL_TrayEntry *record;
    SDL_TrayEntry *showcase;
    SDL_TrayEntry *toggles[SC_PHONE3D_TOGGLE_COUNT]; // NULL if not available
};

// The menu is optional: on failure, a warning is logged
void
sc_phone3d_menu_init(struct sc_phone3d_menu *menu,
                     const struct sc_phone3d_settings *settings, bool control);

void
sc_phone3d_menu_destroy(struct sc_phone3d_menu *menu);

// Reflect the settings (the library of skins included)
//
// Must not be called from a menu callback.
void
sc_phone3d_menu_update(struct sc_phone3d_menu *menu,
                       const struct sc_phone3d_settings *settings);

void
sc_phone3d_menu_set_recording(struct sc_phone3d_menu *menu, bool recording);

struct sc_phone3d_action
sc_phone3d_menu_decode(void *data);

#endif
