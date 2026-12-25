#ifndef SC_PHONE3D_UI_H
#define SC_PHONE3D_UI_H

#include "common.h"

#include <stdbool.h>
#include <SDL3/SDL.h>

#include "game_keys.h"
#include "phone3d.h"
#include "phone3d_list.h"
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
    SC_PHONE3D_ACTION_SCREENSHOT,
    SC_PHONE3D_ACTION_TOGGLE_RECORDING,
    SC_PHONE3D_ACTION_TOGGLE, // enum sc_phone3d_toggle
    SC_PHONE3D_ACTION_OPEN_CAPTURES,
    SC_PHONE3D_ACTION_CHOOSE_CAPTURES,
    SC_PHONE3D_ACTION_ROTATE, // between portrait and landscape
    SC_PHONE3D_ACTION_TOGGLE_SHOWCASE, // start or stop recording it
    SC_PHONE3D_ACTION_SHOWCASE_SHAPE, // enum sc_showcase_shape
    SC_PHONE3D_ACTION_SHOWCASE_MOTION, // enum sc_showcase_motion
    SC_PHONE3D_ACTION_SHOWCASE_TAPS, // 1 to highlight them, 0 otherwise
    SC_PHONE3D_ACTION_SHOWCASE_BACKGROUND, // index in sc_showcase_backgrounds
    SC_PHONE3D_ACTION_OPEN_TOOLS,
    SC_PHONE3D_ACTION_LIST_ITEM, // index in the items of the list
    SC_PHONE3D_ACTION_LIST_ITEM_BUTTON, // index in the items of the list
    SC_PHONE3D_ACTION_LIST_BUTTON, // index in the buttons of the list
    SC_PHONE3D_ACTION_LIST_BACK,
    SC_PHONE3D_ACTION_LIST_CANCEL, // stop what is in progress
    SC_PHONE3D_ACTION_BAR_BUTTON, // index in the buttons of the bar
    SC_PHONE3D_ACTION_BAR_COLOR, // index in sc_annotation_colors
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
    SC_PHONE3D_PANEL_SETTINGS,
    SC_PHONE3D_PANEL_TILT,
    SC_PHONE3D_PANEL_SHOWCASE,
    SC_PHONE3D_PANEL_LIST, // the tools
};

#define SC_PHONE3D_DOCK_BUTTONS 16

#define SC_PHONE3D_BAR_BUTTONS 8

// A small bar over the bottom of the phone, for the tools acting on its screen
//
// It moves to the top (and back) if its background is clicked, to give access
// to what it hides.
struct sc_phone3d_bar {
    bool shown;
    bool top;
    char title[64];
    const char *buttons[SC_PHONE3D_BAR_BUTTONS]; // static strings or NULL
    int second_row; // first button of the second row, 0 if there is none
    unsigned selected; // mask of the highlighted buttons
    int color; // index in sc_annotation_colors, -1 to not show them
};

struct sc_phone3d_ui {
    const struct sc_phone3d_settings *settings;
    struct sc_phone3d *phone;
    bool control; // the device can be controlled
    bool fullscreen; // the window is in fullscreen

    enum sc_phone3d_panel panel;
    int hover; // what is under the pointer
    int pressed; // what the mouse button has been pressed on

    // the card tried on, or SC_PHONE3D_NO_PREVIEW
    int preview_model;
    int preview_skin;
    int preview_color; // of the chosen model

    float scroll; // of the cards, in millimeters
    float scroll_target;

    uint64_t recording_since; // 0 if not recording

    // a message shown for a moment, which opens the captures if clicked
    char toast[64];
    uint64_t toast_at; // 0 if there is none

    // animations
    uint64_t opened_at; // of the sheet
    uint64_t stepped_at;
    float glow[SC_PHONE3D_DOCK_BUTTONS]; // 0 to 1, as hovered
    float switches[SC_PHONE3D_TOGGLE_COUNT]; // 0 (off) to 1 (on)
    bool turning; // the phone turns from (from_*) to (to_*)
    uint64_t turn_at;
    float from_yaw, from_pitch, to_yaw, to_pitch;
    // the view to restore when the sheet is closed
    float saved_yaw, saved_pitch;

    SDL_FColor accent;

    // what the showcase looks like, owned by the caller
    SDL_Texture *showcase_preview;

    // the content of SC_PHONE3D_PANEL_LIST
    struct sc_phone3d_list list;
    SDL_Texture *list_image;
    unsigned list_image_version;
    struct sc_phone3d_text_cache *texts;

    struct sc_phone3d_bar bar;

    // drawn over the screen, NULL if they are hidden
    const struct sc_game_keys *keys;
    enum sc_orientation orientation; // of the content

    // shown in the dock
    int battery_level; // in percents, negative if unknown
    bool battery_charging;
    const char *connection; // static string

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

// The size of the preview of the showcase, or an empty size if it is not shown
struct sc_size
sc_phone3d_ui_get_preview_size(const struct sc_phone3d_ui *ui);

// Draw over the phone (the overlay of struct sc_phone3d)
void
sc_phone3d_ui_render(void *ui, SDL_Renderer *renderer);

// Is the point over the dock or the sheet (or is a slider being dragged)?
bool
sc_phone3d_ui_captures(const struct sc_phone3d_ui *ui, float x, float y);

// Return true if the display must be updated
bool
sc_phone3d_ui_hover(struct sc_phone3d_ui *ui, float x, float y);

// A left click on the interface; return true if the point is over the move
// button or the background of the dock, which may be dragged to move the window
bool
sc_phone3d_ui_press(struct sc_phone3d_ui *ui, float x, float y);

// The window is not dragged anymore; if it has not moved, explain how to use the
// move button if it was the one pressed
void
sc_phone3d_ui_end_move(struct sc_phone3d_ui *ui, bool moved);

// Release of the left button, returning what has been clicked
struct sc_phone3d_action
sc_phone3d_ui_release(struct sc_phone3d_ui *ui, float x, float y);

// Slide the cards by some steps
void
sc_phone3d_ui_scroll(struct sc_phone3d_ui *ui, float steps);

// Show a bar without any button, to be filled by the caller
struct sc_phone3d_bar *
sc_phone3d_ui_open_bar(struct sc_phone3d_ui *ui, const char *title);

void
sc_phone3d_ui_close_bar(struct sc_phone3d_ui *ui);

// Show the list, scrolled to its top
void
sc_phone3d_ui_open_list(struct sc_phone3d_ui *ui);

// Show the choices of the showcase, including its background
void
sc_phone3d_ui_open_showcase(struct sc_phone3d_ui *ui);

void
sc_phone3d_ui_close_panel(struct sc_phone3d_ui *ui);

// Turn the phone to its other side
void
sc_phone3d_ui_flip(struct sc_phone3d_ui *ui);

// The user rotates the phone, which must not be turned anymore
void
sc_phone3d_ui_interrupt_turn(struct sc_phone3d_ui *ui);

// Show the duration of the recording in progress, or stop showing it
void
sc_phone3d_ui_set_recording(struct sc_phone3d_ui *ui, bool recording);

// Show a message for a moment
void
sc_phone3d_ui_show_toast(struct sc_phone3d_ui *ui, const char *text);

// Are there animations to step?
bool
sc_phone3d_ui_is_animating(const struct sc_phone3d_ui *ui);

// Return the delay before the next call to sc_phone3d_ui_step(), in
// milliseconds, or 0 if nothing is changing by itself
uint32_t
sc_phone3d_ui_get_step_delay(const struct sc_phone3d_ui *ui);

void
sc_phone3d_ui_step(struct sc_phone3d_ui *ui);

#endif
