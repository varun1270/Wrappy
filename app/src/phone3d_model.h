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
    SC_PHONE3D_STYLE_NOTHING,
    SC_PHONE3D_STYLE_XIAOMI,
    SC_PHONE3D_STYLE_VIVO,
    SC_PHONE3D_STYLE_OPPO,
};

// what the back is made of, for the phones whose colors do not have the same
enum sc_phone3d_finish {
    SC_PHONE3D_FINISH_PLAIN,
    SC_PHONE3D_FINISH_BAND, // a glossy band at the bottom
    SC_PHONE3D_FINISH_RELIEF, // the same, below a landscape in relief
    SC_PHONE3D_FINISH_SILK, // thin curved folds
    SC_PHONE3D_FINISH_BRUSHED, // thin arcs
    SC_PHONE3D_FINISH_LEATHER,
};

struct sc_phone3d_material {
    float r, g, b;
    // the strength of the highlight, or, for a metal, of the soft reflections of
    // the lights along its curves (1 for a satin finish)
    float specular;
    float shininess; // not used for a metal
    bool metal;
};

struct sc_phone3d_key {
    int side; // 1 for the right side, -1 for the left side
    float top; // from the top edge
    float length;
    float width;
    float protrusion; // 0 if it is flush with the frame
    // SC_PHONE3D_BODY if clicking it does nothing
    enum sc_phone3d_part part;
    bool rocker; // volume up on its upper half, volume down on the other one
    bool accent; // it has the accent color
};

// a color the maker sells the phone in (approximated from its pictures)
struct sc_phone3d_color {
    const char *id; // as saved in the settings
    const char *name; // the official one
    float frame[3];
    float ring[3]; // around the cameras
    float back[6][3]; // from the top to the bottom, SC_PHONE3D_BACK_STOPS
    enum sc_phone3d_finish finish;
    float accent[3]; // the details which stand out, only on some phones
    float depth; // 0 if it is the one of the model
};

#define SC_PHONE3D_MAX_KEYS 5
#define SC_PHONE3D_BACK_STOPS 6
#define SC_PHONE3D_MAX_COLORS 6

// a reflection in the lens of the front camera, from the center of this lens
struct sc_phone3d_glint {
    float x;
    float y;
    float radius;
    float color[3];
};

// what is visible inside the cutout of the front camera
struct sc_phone3d_front_lens {
    float rim_radius; // of the thin ring around the glass
    float rim; // its brightness
    float radius; // of the glass
    float color[3];
    struct sc_phone3d_glint glints[2];
};

struct sc_phone3d_model {
    const char *id; // as given to --phone-model
    const char *name;
    enum sc_phone3d_style style;

    float half_width;
    float half_height;
    float depth;
    float radius; // of the body corners
    // the exponent of the corners: 2 for circles, more for the corners whose
    // curvature starts smoothly (superellipses)
    float corner_power;
    float display_width;
    float display_height;
    float display_radius;
    // the cutout of the front camera, its center being at this distance from
    // the top edge of the body
    float cutout_top;
    float cutout_half_width;
    float cutout_half_height;
    struct sc_phone3d_front_lens front_lens;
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
    struct sc_phone3d_material accent;
    enum sc_phone3d_finish finish; // set by sc_phone3d_model_paint()

    // The back, from the top to the bottom. Its gradient is diagonal: the color
    // is the same after moving by 1 to the right and by back_slope to the top.
    float back_slope;
    float back_colors[SC_PHONE3D_BACK_STOPS][3];

    int color_count;
    struct sc_phone3d_color colors[SC_PHONE3D_MAX_COLORS]; // default first

    int key_count;
    struct sc_phone3d_key keys[SC_PHONE3D_MAX_KEYS];
};

#define SC_PHONE3D_MODEL_COUNT 7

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

// A component of a color (from 0 to 1) in another light: multiplied by diffuse,
// then with white added
//
// Like on a photo, the bright tones are compressed: a color gets more saturated
// in the shade, and whiter in the light. It is unchanged for (1, 0).
float
sc_phone3d_model_light(float color, float diffuse, float white);

#endif
