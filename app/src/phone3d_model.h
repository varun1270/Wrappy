#ifndef SC_PHONE3D_MODEL_H
#define SC_PHONE3D_MODEL_H

#include "common.h"

#include <stdbool.h>

// The phones which may be drawn around the device screen (--phone-model)
//
// All lengths are in millimeters.

enum sc_phone3d_part {
    SC_PHONE3D_OUTSIDE,
    SC_PHONE3D_BODY,
    SC_PHONE3D_SCREEN,
    SC_PHONE3D_POWER,
    SC_PHONE3D_VOLUME_UP,
    SC_PHONE3D_VOLUME_DOWN,
};

// the camera module, the ports and the front cutout
enum sc_phone3d_style {
    SC_PHONE3D_STYLE_GALAXY,
    SC_PHONE3D_STYLE_PIXEL,
    SC_PHONE3D_STYLE_IPHONE,
};

struct sc_phone3d_material {
    float r, g, b;
    float specular;
    float shininess;
    bool metal; // with the glints of the frame
};

struct sc_phone3d_key {
    int side; // 1 for the right side, -1 for the left side
    float top; // from the top edge
    float length;
    // SC_PHONE3D_BODY if clicking it does nothing
    enum sc_phone3d_part part;
    bool rocker; // volume up on its upper half, volume down on the other one
};

// a color the maker sells the phone in (approximated from its pictures)
struct sc_phone3d_color {
    const char *id; // as saved in the settings
    const char *name; // the official one
    float frame[3];
    float ring[3]; // around the cameras
    float back[6][3]; // from the top to the bottom, SC_PHONE3D_BACK_STOPS
};

#define SC_PHONE3D_MAX_KEYS 5
#define SC_PHONE3D_BACK_STOPS 6
#define SC_PHONE3D_MAX_COLORS 6

struct sc_phone3d_model {
    const char *id; // as given to --phone-model
    const char *name;
    enum sc_phone3d_style style;

    float half_width;
    float half_height;
    float depth;
    float radius; // of the body corners
    float display_width;
    float display_height;
    float display_radius;
    float protrusion; // the highest point of the cameras
    bool s_pen;

    // the finish of the metal (their colors are set by
    // sc_phone3d_model_paint())
    struct sc_phone3d_material frame;
    struct sc_phone3d_material button;
    struct sc_phone3d_material ring; // around the cameras
    // small details, tinted like the frame
    struct sc_phone3d_material antenna;
    struct sc_phone3d_material groove;
    struct sc_phone3d_material pale;

    // the back, from the top to the bottom
    float back_colors[SC_PHONE3D_BACK_STOPS][3];

    int color_count;
    struct sc_phone3d_color colors[SC_PHONE3D_MAX_COLORS]; // default first

    int key_count;
    struct sc_phone3d_key keys[SC_PHONE3D_MAX_KEYS];
};

#define SC_PHONE3D_MODEL_COUNT 3

// the models, the first one being the default
extern const struct sc_phone3d_model sc_phone3d_models[SC_PHONE3D_MODEL_COUNT];

// Return the index of the model with this id, or -1 if there is none
int
sc_phone3d_model_find(const char *id);

// Return the index of the color of this model with this id, or -1 if there is
// none
int
sc_phone3d_color_find(const struct sc_phone3d_model *model, const char *id);

// Copy a model, painted in one of its colors
void
sc_phone3d_model_paint(struct sc_phone3d_model *painted,
                       const struct sc_phone3d_model *model, int color);

#endif
