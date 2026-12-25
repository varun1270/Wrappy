#ifndef SC_PHONE3D_LIST_H
#define SC_PHONE3D_LIST_H

#include "common.h"

#include <stdbool.h>
#include <SDL3/SDL.h>

// The content of a sheet listing things (files, applications...), filled by the
// tools and drawn by the interface of the 3D phone

#define SC_PHONE3D_LIST_BUTTONS 3

enum sc_phone3d_icon {
    SC_PHONE3D_ICON_NONE,
    SC_PHONE3D_ICON_FILES,
    SC_PHONE3D_ICON_APPS,
    SC_PHONE3D_ICON_WINDOW,
    SC_PHONE3D_ICON_DRAW,
    SC_PHONE3D_ICON_TEXT,
    SC_PHONE3D_ICON_REPLAY,
    SC_PHONE3D_ICON_REPORT,
    SC_PHONE3D_ICON_MACROS,
    SC_PHONE3D_ICON_KEYS,
    SC_PHONE3D_ICON_NOTIFICATIONS,
    SC_PHONE3D_ICON_ALERTS,
    SC_PHONE3D_ICON_TESTS,
    SC_PHONE3D_ICON_PHONES,
    SC_PHONE3D_ICON_PAIR,
    SC_PHONE3D_ICON_BACKGROUND,
};

struct sc_phone3d_list_item {
    char *label;
    char *detail; // below the label, may be NULL
    const char *button; // on the right, NULL if none (static string)
    bool marked; // highlighted (selected, enabled...)
    enum sc_phone3d_icon icon; // only drawn on tiles
    int id; // free for the caller
};

struct sc_phone3d_list {
    const char *category; // above the title (static string)
    char title[128];
    char message[128]; // shown instead of the items if there are none
    bool tiles; // show a grid of icons, the details being those of the title
    bool has_back; // show a button to come back to the previous list

    struct sc_phone3d_list_item *items;
    int count;
    int cap;

    bool searchable;
    char query[64];
    int *shown; // the indices of the items matching the query
    int shown_count;

    const char *buttons[SC_PHONE3D_LIST_BUTTONS]; // static strings or NULL

    float progress; // 0 to 1, negative if none
    char progress_text[128];

    SDL_Surface *image; // shown above the items, NULL if none
    unsigned image_version; // incremented when it changes
};

void
sc_phone3d_list_init(struct sc_phone3d_list *list);

void
sc_phone3d_list_destroy(struct sc_phone3d_list *list);

// Remove the items, the image, the buttons and the query
//
// The progress is kept: the transfers go on whatever is listed.
void
sc_phone3d_list_reset(struct sc_phone3d_list *list, const char *category,
                      const char *title);

// Remove only the items
void
sc_phone3d_list_clear_items(struct sc_phone3d_list *list);

// Return the new item, or NULL on error (the strings are copied)
//
// sc_phone3d_list_filter() must be called once all the items are added.
struct sc_phone3d_list_item *
sc_phone3d_list_add(struct sc_phone3d_list *list, const char *label,
                    const char *detail, int id);

// Apply the query
void
sc_phone3d_list_filter(struct sc_phone3d_list *list);

// Edit the query, return true if it has changed
bool
sc_phone3d_list_type(struct sc_phone3d_list *list, const char *text);

bool
sc_phone3d_list_erase(struct sc_phone3d_list *list);

// Take ownership of the image
void
sc_phone3d_list_set_image(struct sc_phone3d_list *list, SDL_Surface *image);

#endif
