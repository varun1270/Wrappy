#ifndef WRAPPY_LINK_PHONE_BRIDGE_H
#define WRAPPY_LINK_PHONE_BRIDGE_H

#include <stdbool.h>
#include <stdint.h>

#include "VirtualDisplay.h"

// The 3D phones of Wrappy (app/src/phone3d.c), drawn into a picture
//
// Pictures are RGBA, with premultiplied alpha. Except where noted, everything
// must be called from the same serial queue.

struct link_phone3d;

// Must be called once, from the main thread, before the other functions
bool
link_phone3d_init(void);

// Return NULL on error
struct link_phone3d *
link_phone3d_create(void);

void
link_phone3d_destroy(struct link_phone3d *phone);

// Draw the phone with these ids, as in the settings of Wrappy. The defaults are
// used if they are unknown.
void
link_phone3d_set_model(struct link_phone3d *phone, const char *model,
                       const char *color);

// The artwork which wraps the phone, or none if pixels is NULL
void
link_phone3d_set_skin(struct link_phone3d *phone, const uint8_t *pixels,
                      int width, int height);

// What is on its screen
void
link_phone3d_set_screen(struct link_phone3d *phone, const uint8_t *pixels,
                        int width, int height);

// The height of the screen of a model, for a width of 1 (from any thread)
float
link_phone3d_get_screen_ratio(const char *model);

// Draw the phone, in the middle of a picture which is larger by margin on every
// side. The angles are in radians, and light is how much its flash is lit, from 0
// to 1.
bool
link_phone3d_draw(struct link_phone3d *phone, int width, int height, int margin,
                  float yaw, float pitch, float roll, bool local_pitch, float light, uint8_t *pixels);

#endif
