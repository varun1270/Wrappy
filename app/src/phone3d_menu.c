#include "phone3d_menu.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "events.h"
#include "icon.h"
#include "util/log.h"

// an action packed in a pointer, not to allocate memory for the events
static void *
encode(enum sc_phone3d_action_type type, int index) {
    assert(index >= -1 && index < 0xFFFF);
    return (void *) (uintptr_t) ((uint32_t) type << 16 | (index + 1));
}

struct sc_phone3d_action
sc_phone3d_menu_decode(void *data) {
    uint32_t value = (uintptr_t) data;
    struct sc_phone3d_action action = {
        .type = value >> 16,
        .index = (int) (value & 0xFFFF) - 1,
    };
    return action;
}

static void SDLCALL
on_click(void *userdata, SDL_TrayEntry *entry) {
    (void) entry;

    bool ok;
    if (sc_phone3d_menu_decode(userdata).type == SC_PHONE3D_ACTION_QUIT) {
        // also handled once the device is disconnected
        ok = sc_push_event(SDL_EVENT_QUIT);
    } else {
        ok = sc_push_event_with_data(SC_EVENT_PHONE3D_ACTION, userdata);
    }
    (void) ok; // ignore failure
}

static SDL_TrayEntry *
add_entry(SDL_TrayMenu *menu, const char *label, SDL_TrayEntryFlags flags,
          enum sc_phone3d_action_type type, int index) {
    SDL_TrayEntry *entry = SDL_InsertTrayEntryAt(menu, -1, label, flags);
    if (entry && type != SC_PHONE3D_ACTION_NONE) {
        SDL_SetTrayEntryCallback(entry, on_click, encode(type, index));
    }
    return entry;
}

static void
add_button(SDL_TrayMenu *menu, const char *label,
           enum sc_phone3d_action_type type) {
    add_entry(menu, label, SDL_TRAYENTRY_BUTTON, type, 0);
}

static void
add_separator(SDL_TrayMenu *menu) {
    add_entry(menu, NULL, SDL_TRAYENTRY_BUTTON, SC_PHONE3D_ACTION_NONE, 0);
}

static SDL_TrayMenu *
add_submenu(SDL_TrayMenu *menu, const char *label) {
    SDL_TrayEntry *entry = SDL_InsertTrayEntryAt(menu, -1, label,
                                                 SDL_TRAYENTRY_SUBMENU);
    return entry ? SDL_CreateTraySubmenu(entry) : NULL;
}

static void
clear(SDL_TrayMenu *menu) {
    int count;
    const SDL_TrayEntry **entries = SDL_GetTrayEntries(menu, &count);
    while (entries && count) {
        SDL_RemoveTrayEntry((SDL_TrayEntry *) entries[0]);
        entries = SDL_GetTrayEntries(menu, &count);
    }
}

// the colors of the chosen model
static void
fill_colors(struct sc_phone3d_menu *menu,
            const struct sc_phone3d_settings *settings) {
    clear(menu->colors);

    const struct sc_phone3d_model *model = &sc_phone3d_models[settings->model];
    for (int i = 0; i < model->color_count; ++i) {
        SDL_TrayEntryFlags flags = SDL_TRAYENTRY_CHECKBOX;
        if (i == settings->colors[settings->model]) {
            flags |= SDL_TRAYENTRY_CHECKED;
        }
        add_entry(menu->colors, model->colors[i].name, flags,
                  SC_PHONE3D_ACTION_SELECT_COLOR, i);
    }
}

static void
fill_skins(struct sc_phone3d_menu *menu,
           const struct sc_phone3d_settings *settings) {
    clear(menu->skins);

    for (int i = -1; i < settings->skin_count; ++i) {
        const char *label = i < 0 ? "None" : settings->skins[i];
        SDL_TrayEntryFlags flags = SDL_TRAYENTRY_CHECKBOX;
        if (i == settings->skin) {
            flags |= SDL_TRAYENTRY_CHECKED;
        }
        add_entry(menu->skins, label, flags, SC_PHONE3D_ACTION_SELECT_SKIN, i);
    }
    add_separator(menu->skins);
    add_button(menu->skins, "Add image\u2026", SC_PHONE3D_ACTION_ADD_SKIN);
    add_button(menu->skins, "Open skins folder",
               SC_PHONE3D_ACTION_OPEN_SKINS_FOLDER);
}

void
sc_phone3d_menu_init(struct sc_phone3d_menu *menu,
                     const struct sc_phone3d_settings *settings,
                     bool control) {
    memset(menu, 0, sizeof(*menu));

    SDL_Surface *icon = sc_icon_load(SC_ICON_FILENAME_WRAPPY);
    menu->tray = SDL_CreateTray(icon, "Wrappy 3D phone");
    if (icon) {
        sc_icon_destroy(icon);
    }
    if (!menu->tray) {
        LOGW("Could not create the menu: %s", SDL_GetError());
        return;
    }

    SDL_TrayMenu *root = SDL_CreateTrayMenu(menu->tray);
    SDL_TrayMenu *models = root ? add_submenu(root, "Phone") : NULL;
    menu->colors = root ? add_submenu(root, "Color") : NULL;
    menu->skins = root ? add_submenu(root, "Skin") : NULL;
    if (!models || !menu->colors || !menu->skins) {
        LOGW("Could not fill the menu: %s", SDL_GetError());
        SDL_DestroyTray(menu->tray);
        menu->tray = NULL;
        return;
    }

    for (int i = 0; i < SC_PHONE3D_MODEL_COUNT; ++i) {
        menu->models[i] =
            add_entry(models, sc_phone3d_models[i].name,
                      SDL_TRAYENTRY_CHECKBOX, SC_PHONE3D_ACTION_SELECT_MODEL,
                      i);
    }

    add_separator(root);
    add_button(root, "Flip front / back", SC_PHONE3D_ACTION_FLIP);
    if (control) {
        add_button(root, "Back", SC_PHONE3D_ACTION_BACK);
        add_button(root, "Home", SC_PHONE3D_ACTION_HOME);
        add_button(root, "Recent apps", SC_PHONE3D_ACTION_APP_SWITCH);
        add_button(root, "Portrait / landscape", SC_PHONE3D_ACTION_ROTATE);
        add_button(root, "Power", SC_PHONE3D_ACTION_POWER);
        add_button(root, "Volume up", SC_PHONE3D_ACTION_VOLUME_UP);
        add_button(root, "Volume down", SC_PHONE3D_ACTION_VOLUME_DOWN);
    }

    add_separator(root);
    add_button(root, "Take screenshot", SC_PHONE3D_ACTION_SCREENSHOT);
    menu->record = add_entry(root, "Start recording", SDL_TRAYENTRY_BUTTON,
                             SC_PHONE3D_ACTION_TOGGLE_RECORDING, 0);
    menu->showcase = add_entry(root, "Record showcase", SDL_TRAYENTRY_BUTTON,
                               SC_PHONE3D_ACTION_TOGGLE_SHOWCASE, 0);
    add_button(root, "Open captures folder", SC_PHONE3D_ACTION_OPEN_CAPTURES);
    add_button(root, "Change captures folder\u2026",
               SC_PHONE3D_ACTION_CHOOSE_CAPTURES);

    add_separator(root);
    for (int i = 0; i < SC_PHONE3D_TOGGLE_COUNT; ++i) {
        if (i != SC_PHONE3D_TOGGLE_SCREEN_OFF || control) {
            menu->toggles[i] =
                add_entry(root, sc_phone3d_toggle_names[i],
                          SDL_TRAYENTRY_CHECKBOX, SC_PHONE3D_ACTION_TOGGLE, i);
        }
    }
    menu->buttons = add_entry(root, "Show buttons", SDL_TRAYENTRY_CHECKBOX,
                              SC_PHONE3D_ACTION_TOGGLE_BUTTONS, 0);
    add_button(root, "Fullscreen", SC_PHONE3D_ACTION_FULLSCREEN);
    add_separator(root);
    add_button(root, "Quit Wrappy", SC_PHONE3D_ACTION_QUIT);

    sc_phone3d_menu_update(menu, settings);
}

void
sc_phone3d_menu_destroy(struct sc_phone3d_menu *menu) {
    SDL_DestroyTray(menu->tray); // NULL is accepted
    menu->tray = NULL;
}

void
sc_phone3d_menu_update(struct sc_phone3d_menu *menu,
                       const struct sc_phone3d_settings *settings) {
    if (!menu->tray) {
        return;
    }

    for (int i = 0; i < SC_PHONE3D_MODEL_COUNT; ++i) {
        if (menu->models[i]) {
            SDL_SetTrayEntryChecked(menu->models[i], i == settings->model);
        }
    }
    if (menu->buttons) {
        SDL_SetTrayEntryChecked(menu->buttons, settings->buttons);
    }
    for (int i = 0; i < SC_PHONE3D_TOGGLE_COUNT; ++i) {
        if (menu->toggles[i]) {
            SDL_SetTrayEntryChecked(menu->toggles[i], settings->toggles[i]);
        }
    }
    fill_colors(menu, settings);
    fill_skins(menu, settings);
}

void
sc_phone3d_menu_set_recording(struct sc_phone3d_menu *menu, bool recording) {
    if (menu->tray && menu->record) {
        SDL_SetTrayEntryLabel(menu->record, recording ? "Stop recording"
                                                      : "Start recording");
    }
    if (menu->tray && menu->showcase) {
        // only one recording at a time
        SDL_SetTrayEntryEnabled(menu->showcase, !recording);
    }
}
