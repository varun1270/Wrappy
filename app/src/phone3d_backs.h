#ifndef SC_PHONE3D_BACKS_H
#define SC_PHONE3D_BACKS_H

#include "common.h"

#include "phone3d_model.h"

struct sc_canvas;

// The backs of the 3D phones made of many parts, painted shape after shape
// (the plain ones are painted by phone3d_skin.c)
//
// All positions are in millimeters from the left and top edges of the back.

// the round glass over the cameras
struct sc_phone3d_disc {
    float left;
    float top;
    float radius;
};

// Return the round glass over the cameras, or NULL if the phone has none
const struct sc_phone3d_disc *
sc_phone3d_backs_get_disc(const struct sc_phone3d_model *model);

// Is the back painted here?
bool
sc_phone3d_backs_is_detailed(const struct sc_phone3d_model *model);

void
sc_phone3d_backs_paint(struct sc_canvas *canvas,
                       const struct sc_phone3d_model *model);

// Paint what is under the round glass
void
sc_phone3d_backs_paint_disc(struct sc_canvas *canvas,
                            const struct sc_phone3d_model *model);

// The outline of the glass from its center, at an angle in radians.
float
sc_phone3d_backs_get_disc_radius(const struct sc_phone3d_model *model,
                                float angle);

// How much of the point (x, y) is covered by the round glass, from 0 to 1
float
sc_phone3d_backs_get_disc_cover(const struct sc_phone3d_model *model, float x,
                                float y);

#endif
