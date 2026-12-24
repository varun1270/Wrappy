#ifndef SC_PHONE3D_H
#define SC_PHONE3D_H

#include "common.h"

#include <stdbool.h>
#include <SDL3/SDL.h>

#include "coords.h"
#include "options.h"

// A 3D Samsung Galaxy S26 Ultra drawn around the device screen (--phone-3d),
// which can be rotated to be seen from any side.
//
// All coordinates "x, y" are in renderer pixels, and "u, v" are normalized
// coordinates in the content (the device screen as displayed, after the display
// orientation is applied).

enum sc_phone3d_part {
    SC_PHONE3D_OUTSIDE,
    SC_PHONE3D_BODY,
    SC_PHONE3D_SCREEN,
    SC_PHONE3D_POWER,
    SC_PHONE3D_VOLUME_UP,
    SC_PHONE3D_VOLUME_DOWN,
};

// what the current mouse drag is doing
enum sc_phone3d_drag {
    SC_PHONE3D_DRAG_NONE,
    SC_PHONE3D_DRAG_ROTATE,
    SC_PHONE3D_DRAG_MOVE, // move the window
    SC_PHONE3D_DRAG_BUTTON, // holding a side button
    SC_PHONE3D_DRAG_SCREEN, // forwarded to the device
};

struct sc_phone3d {
    float yaw; // radians, around the vertical axis
    float pitch; // radians, around the horizontal axis

    enum sc_phone3d_drag drag;
    enum sc_phone3d_part pressed; // side button being held
    float move_x; // cursor position in the window while moving it
    float move_y;

    // set by sc_phone3d_layout()
    float content_width; // size of the content on the display, in millimeters
    float content_height;
    bool landscape;
    float center_x;
    float center_y;
    float focal;

    // created on first rendering
    SDL_Texture *back_texture;
    SDL_Texture *lens_texture;
    SDL_Texture *flash_texture;
    SDL_Texture *back_reflection;
    SDL_Texture *screen_reflection;
    // the phone is drawn there at twice the size, then scaled down, to smooth
    // its edges
    SDL_Texture *canvas;

    // the artwork wrapping the back and the sides, or NULL
    SDL_Surface *skin_image;
    SDL_Texture *skin_texture;
};

void
sc_phone3d_init(struct sc_phone3d *phone);

// Wrap the phone in this RGBA32 image (the phone takes ownership of it)
void
sc_phone3d_set_skin(struct sc_phone3d *phone, SDL_Surface *image);

// Destroy the textures (must be called before destroying the renderer)
void
sc_phone3d_destroy(struct sc_phone3d *phone);

// Return the size the window must have (up to a scale factor) so that the phone
// fits around a content of the given size
struct sc_size
sc_phone3d_get_footprint(struct sc_size content_size);

// Must be called before any of the functions below
void
sc_phone3d_layout(struct sc_phone3d *phone, struct sc_size viewport,
                  struct sc_size content_size);

// Rotate according to a pointer move
void
sc_phone3d_rotate(struct sc_phone3d *phone, float dx, float dy);

// Face the screen exactly if it is almost facing the viewer
void
sc_phone3d_snap(struct sc_phone3d *phone);

void
sc_phone3d_reset_view(struct sc_phone3d *phone);

// What is under the given point?
enum sc_phone3d_part
sc_phone3d_hit(const struct sc_phone3d *phone, float x, float y);

// Convert a point to content coordinates
//
// Return false if the screen is not facing the viewer. The result is outside
// [0; 1] if the point is not over the screen.
bool
sc_phone3d_unproject(const struct sc_phone3d *phone, float x, float y,
                     float *u, float *v);

// Convert content coordinates to a point
void
sc_phone3d_project(const struct sc_phone3d *phone, float u, float v,
                   float *x, float *y);

// Render the phone with the given texture on its screen
//
// The texture may be NULL (the screen is off). If frame_size is not NULL, it is
// the part of the texture containing the video frame, which covers the screen.
// Otherwise, the texture is an icon, drawn in the middle of the screen.
void
sc_phone3d_render(struct sc_phone3d *phone, SDL_Renderer *renderer,
                  SDL_Texture *texture, const struct sc_size *frame_size,
                  enum sc_orientation orientation);

#endif
