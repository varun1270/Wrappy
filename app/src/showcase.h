#ifndef SC_SHOWCASE_H
#define SC_SHOWCASE_H

#include "common.h"

#include <stdbool.h>
#include <stdint.h>
#include <SDL3/SDL.h>

#include "coords.h"
#include "options.h"
#include "phone3d.h"

// A scene to present the 3D phone in a video: the phone in front of a
// background, moving slowly, with the touches highlighted

enum sc_showcase_shape {
    SC_SHOWCASE_SHAPE_TALL,
    SC_SHOWCASE_SHAPE_SQUARE,
    SC_SHOWCASE_SHAPE_WIDE,
    SC_SHOWCASE_SHAPE_COUNT,
};

enum sc_showcase_motion {
    SC_SHOWCASE_MOTION_STILL,
    SC_SHOWCASE_MOTION_SWAY,
    SC_SHOWCASE_MOTION_SPIN,
    SC_SHOWCASE_MOTION_COUNT,
};

#define SC_SHOWCASE_BACKGROUND_IMAGE 6
#define SC_SHOWCASE_BACKGROUND_COUNT 7

struct sc_showcase_background {
    const char *id;
    const char *name;
    float top[3]; // at the top left
    float bottom[3]; // at the bottom right
    float glow[4]; // behind the phone, transparent for none
};

extern const char *const sc_showcase_shape_names[SC_SHOWCASE_SHAPE_COUNT];
extern const char *const sc_showcase_motion_names[SC_SHOWCASE_MOTION_COUNT];
extern const struct sc_showcase_background
sc_showcase_backgrounds[SC_SHOWCASE_BACKGROUND_COUNT];

struct sc_showcase_config {
    enum sc_showcase_shape shape;
    enum sc_showcase_motion motion;
    int background; // index in sc_showcase_backgrounds
    bool taps; // highlight the touches
};

// The last touch of the screen, in content coordinates (see phone3d.h)
struct sc_showcase_touch {
    bool down;
    float u;
    float v;
    uint64_t down_at; // in milliseconds, 0 if there has been none
    uint64_t up_at;
};

// What is necessary to render the scene at a given size
struct sc_showcase {
    SDL_Texture *target; // the result
    SDL_Texture *canvas; // see struct sc_phone3d
};

// The size of the video, in pixels
struct sc_size
sc_showcase_get_size(enum sc_showcase_shape shape);

// Where the camera is after some time, relative to the view of the user
void
sc_showcase_get_motion(enum sc_showcase_motion motion, uint64_t elapsed_ms,
                       float *yaw, float *pitch);

void
sc_showcase_init(struct sc_showcase *showcase);

// Must be called before destroying the renderer
void
sc_showcase_destroy(struct sc_showcase *showcase);

// Render the scene to showcase->target, at the given time (in milliseconds)
//
// The phone is as the user rotated it, plus the motion. For the texture,
// frame_size and orientation, see sc_phone3d_render().
bool
sc_showcase_render(struct sc_showcase *showcase, SDL_Renderer *renderer,
                   struct sc_size size, const struct sc_showcase_config *config,
                   const struct sc_showcase_touch *touch, uint64_t now,
                   uint64_t elapsed, struct sc_phone3d *phone,
                   struct sc_size content_size, SDL_Texture *texture,
                   const struct sc_size *frame_size,
                   enum sc_orientation orientation, SDL_Texture *background);

#endif
