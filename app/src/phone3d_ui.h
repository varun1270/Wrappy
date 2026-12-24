#ifndef SC_PHONE3D_UI_H
#define SC_PHONE3D_UI_H

#include "common.h"

#include <stdbool.h>
#include <SDL3/SDL.h>

#include "phone3d.h"
#include "phone3d_settings.h"

// The interface of the 3D phone: a dock of glass buttons beside it, and a sheet
// to try phones and skins on
//
// While the sheet is open, the phone shows its back, and hovering a card or a
// color puts it on the phone before choosing it.
//
// All coordinates are in renderer pixels, and times in milliseconds.

// what the user asked, from the buttons or from the menu
enum sc_phone3d_action_type {
    SC_PHONE3D_ACTION_NONE,
    SC_PHONE3D_ACTION_SELECT_MODEL, // index in sc_phone3d_models
    SC_PHONE3D_ACTION_SELECT_SKIN, // index in the library, -1 for none
    SC_PHONE3D_ACTION_ADD_SKIN,
    SC_PHONE3D_ACTION_OPEN_SKINS_FOLDER,
    SC_PHONE3D_ACTION_FLIP,
    SC_PHONE3D_ACTION_BACK,
    SC_PHONE3D_ACTION_HOME,
    SC_PHONE3D_ACTION_APP_SWITCH,
    SC_PHONE3D_ACTION_POWER,
    SC_PHONE3D_ACTION_VOLUME_UP,
    SC_PHONE3D_ACTION_VOLUME_DOWN,
    SC_PHONE3D_ACTION_TOGGLE_BUTTONS,
    SC_PHONE3D_ACTION_FULLSCREEN,
    SC_PHONE3D_ACTION_QUIT,
    SC_PHONE3D_ACTION_SELECT_COLOR, // index in the colors of the model
};

struct sc_phone3d_action {
    enum sc_phone3d_action_type type;
    int index;
};

// the width of the dock, to reserve beside the phone (in millimeters)
#define SC_PHONE3D_UI_WIDTH 13.f

// nothing is being tried on
#define SC_PHONE3D_NO_PREVIEW -2

enum sc_phone3d_panel {
    SC_PHONE3D_PANEL_NONE,
    SC_PHONE3D_PANEL_MODELS,
    SC_PHONE3D_PANEL_SKINS,
};

#define SC_PHONE3D_DOCK_BUTTONS 7

struct sc_phone3d_ui {
    const struct sc_phone3d_settings *settings;
    struct sc_phone3d *phone;
    bool control; // the device can be controlled

    enum sc_phone3d_panel panel;
    int hover; // what is under the pointer
    int pressed; // what the mouse button has been pressed on

    // the card tried on, or SC_PHONE3D_NO_PREVIEW
    int preview_model;
    int preview_skin;
    int preview_color; // of the chosen model

    float scroll; // of the cards, in millimeters
    float scroll_target;

    // animations
    uint64_t opened_at; // of the sheet
    uint64_t stepped_at;
    float glow[SC_PHONE3D_DOCK_BUTTONS]; // 0 to 1, as hovered
    bool turning; // the phone turns from (from_*) to (to_*)
    uint64_t turn_at;
    float from_yaw, from_pitch, to_yaw, to_pitch;
    // the view to restore when the sheet is closed
    float saved_yaw, saved_pitch;

    SDL_FColor accent;

    // set by sc_phone3d_ui_prepare()
    struct sc_size viewport;
    float unit; // pixels per millimeter

    float thumbnail_w; // the size the thumbnails are painted at
    SDL_Texture *model_thumbnails[SC_PHONE3D_MODEL_COUNT];
    int thumbnail_colors[SC_PHONE3D_MODEL_COUNT];
    SDL_Texture **skin_thumbnails;
    int skin_thumbnail_count;
};

void
sc_phone3d_ui_init(struct sc_phone3d_ui *ui,
                   const struct sc_phone3d_settings *settings,
                   struct sc_phone3d *phone, bool control);

// Destroy the textures (must be called before destroying the renderer)
void
sc_phone3d_ui_destroy(struct sc_phone3d_ui *ui);

// To be called when the library of skins changes
void
sc_phone3d_ui_reset_skins(struct sc_phone3d_ui *ui);

// Take the accent color from the skin, or from the color of the frame of the
// phone if the skin is NULL
void
sc_phone3d_ui_set_theme(struct sc_phone3d_ui *ui, const SDL_Surface *skin,
                        const float frame[3]);

// To be called before rendering the phone, to compute the layout and paint the
// thumbnails (which changes the render target)
void
sc_phone3d_ui_prepare(struct sc_phone3d_ui *ui, SDL_Renderer *renderer,
                      struct sc_size viewport, bool landscape);

// Draw over the phone (the overlay of struct sc_phone3d)
void
sc_phone3d_ui_render(void *ui, SDL_Renderer *renderer);

// Is the point over the dock or the sheet?
bool
sc_phone3d_ui_captures(const struct sc_phone3d_ui *ui, float x, float y);

// Return true if the display must be updated
bool
sc_phone3d_ui_hover(struct sc_phone3d_ui *ui, float x, float y);

// A left click on the interface; return true if the point is over the
// background of the dock, which may be dragged to move the window
bool
sc_phone3d_ui_press(struct sc_phone3d_ui *ui, float x, float y);

// Release of the left button, returning what has been clicked
struct sc_phone3d_action
sc_phone3d_ui_release(struct sc_phone3d_ui *ui, float x, float y);

// Slide the cards by some steps
void
sc_phone3d_ui_scroll(struct sc_phone3d_ui *ui, float steps);

void
sc_phone3d_ui_close_panel(struct sc_phone3d_ui *ui);

// Turn the phone to its other side
void
sc_phone3d_ui_flip(struct sc_phone3d_ui *ui);

// The user rotates the phone, which must not be turned anymore
void
sc_phone3d_ui_interrupt_turn(struct sc_phone3d_ui *ui);

// Are there animations to step?
bool
sc_phone3d_ui_is_animating(const struct sc_phone3d_ui *ui);

void
sc_phone3d_ui_step(struct sc_phone3d_ui *ui);

#endif
