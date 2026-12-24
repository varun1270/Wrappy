#include "phone3d_model.h"

#include <assert.h>
#include <math.h>
#include <string.h>

// The sizes of the iPhone are those of the drawing Apple publishes for the makers
// of accessories. The body and display sizes of the other phones are the
// published ones, their details and all the colors are measured on the pictures
// of their makers.
const struct sc_phone3d_model sc_phone3d_models[SC_PHONE3D_MODEL_COUNT] = {
    {
        .id = "s26-ultra",
        .name = "Galaxy S26 Ultra",
        .style = SC_PHONE3D_STYLE_GALAXY,
        .half_width = 78.1f / 2,
        .half_height = 163.6f / 2,
        .depth = 7.9f,
        .radius = 7.7f,
        .corner_power = 2,
        .display_width = 73.4f, // 6.9" 1440x3120
        .display_height = 159.0f,
        .display_radius = 5.6f,
        .cutout_top = 6.4f,
        .cutout_half_width = 2.f,
        .cutout_half_height = 2.f,
        .protrusion = 4.55f,
        .s_pen = true,
        .back_slope = 0.61f,
        .frame = {.specular = 0.45f, .metal = true},
        .button = {.specular = 0.45f, .metal = true},
        .ring = {.specular = 0.60f, .metal = true},
        .antenna = {.specular = 0.40f, .metal = true},
        .groove = {.specular = 0.10f, .shininess = 8},
        .pale = {.specular = 0.40f, .metal = true},
        .color_count = 6,
        .colors = {
            {
                "cobalt-violet", "Cobalt Violet",
                {0.545f, 0.541f, 0.635f},
                {0.588f, 0.584f, 0.682f},
                {
                    {173, 175, 200},
                    {151, 152, 177},
                    {109, 109, 134},
                    {73, 74, 98},
                    {53, 53, 78},
                    {44, 47, 72},
                },
            },
            {
                "black", "Black",
                {0.349f, 0.357f, 0.365f},
                {0.361f, 0.373f, 0.388f},
                {
                    {109, 113, 118},
                    {94, 98, 103},
                    {66, 70, 76},
                    {43, 47, 52},
                    {30, 33, 39},
                    {24, 29, 33},
                },
            },
            {
                "white", "White",
                {0.812f, 0.812f, 0.820f},
                {0.910f, 0.910f, 0.922f},
                {
                    {255, 255, 255},
                    {255, 255, 255},
                    {255, 255, 255},
                    {250, 251, 253},
                    {248, 247, 251},
                    {246, 245, 251},
                },
            },
            {
                "sky-blue", "Sky Blue",
                {0.812f, 0.855f, 0.894f},
                {0.871f, 0.914f, 0.953f},
                {
                    {239, 247, 253},
                    {229, 239, 248},
                    {215, 227, 239},
                    {200, 218, 229},
                    {192, 212, 225},
                    {182, 212, 221},
                },
            },
            {
                "silver-shadow", "Silver Shadow",
                {0.769f, 0.776f, 0.780f},
                {0.816f, 0.824f, 0.831f},
                {
                    {244, 246, 247},
                    {223, 225, 226},
                    {185, 187, 188},
                    {144, 146, 148},
                    {115, 117, 119},
                    {103, 105, 107},
                },
            },
            {
                "pink-gold", "Pink Gold",
                {0.933f, 0.886f, 0.859f},
                {0.965f, 0.922f, 0.890f},
                {
                    {255, 246, 237},
                    {253, 241, 232},
                    {244, 231, 220},
                    {234, 218, 206},
                    {230, 211, 197},
                    {226, 207, 193},
                },
            },
        },
        .key_count = 2,
        .keys = {
            {1, 31.15f, 19.85f, 2.6f, 0.55f, SC_PHONE3D_VOLUME_UP, true},
            {1, 61.f, 12.9f, 2.6f, 0.55f, SC_PHONE3D_POWER, false},
        },
    },
    {
        .id = "pixel-10-pro",
        .name = "Pixel 10 Pro",
        .style = SC_PHONE3D_STYLE_PIXEL,
        .half_width = 72.0f / 2,
        .half_height = 152.8f / 2,
        .depth = 8.6f,
        .radius = 12.2f,
        .corner_power = 2,
        .display_width = 65.7f, // 6.3" 1280x2856
        .display_height = 146.6f,
        .display_radius = 9.25f,
        .cutout_top = 8.4f,
        .cutout_half_width = 2.25f,
        .cutout_half_height = 2.25f,
        .protrusion = 3.4f,
        .back_slope = 0.115f,
        .frame = {.specular = 0.50f, .metal = true},
        .button = {.specular = 0.50f, .metal = true},
        .ring = {.specular = 0.60f, .metal = true},
        .antenna = {.specular = 0.40f, .metal = true},
        .groove = {.specular = 0.10f, .shininess = 8},
        .pale = {.specular = 0.40f, .metal = true},
        .color_count = 4,
        .colors = {
            {
                "moonstone", "Moonstone",
                {0.784f, 0.812f, 0.875f},
                {0.659f, 0.682f, 0.737f},
                {
                    {153, 159, 174},
                    {143, 149, 164},
                    {129, 135, 152},
                    {114, 120, 137},
                    {104, 110, 127},
                    {98, 104, 122},
                },
            },
            {
                "obsidian", "Obsidian",
                {0.596f, 0.616f, 0.616f},
                {0.502f, 0.518f, 0.518f},
                {
                    {98, 102, 102},
                    {85, 89, 89},
                    {69, 73, 73},
                    {50, 54, 54},
                    {37, 41, 41},
                    {30, 34, 34},
                },
            },
            {
                "porcelain", "Porcelain",
                {0.890f, 0.851f, 0.796f},
                {0.922f, 0.875f, 0.812f},
                {
                    {254, 249, 240},
                    {249, 244, 236},
                    {242, 237, 231},
                    {235, 230, 224},
                    {230, 225, 220},
                    {227, 222, 218},
                },
            },
            {
                "jade", "Jade",
                {0.898f, 0.859f, 0.776f},
                {0.875f, 0.827f, 0.753f},
                {
                    {230, 241, 217},
                    {223, 235, 209},
                    {215, 228, 199},
                    {205, 220, 188},
                    {198, 214, 180},
                    {194, 211, 175},
                },
            },
        },
        .key_count = 2,
        .keys = {
            {1, 42.5f, 13.f, 2.4f, 0.45f, SC_PHONE3D_POWER, false},
            {1, 61.5f, 21.5f, 2.4f, 0.45f, SC_PHONE3D_VOLUME_UP, true},
        },
    },
    {
        .id = "iphone-17-pro",
        .name = "iPhone 17 Pro",
        .style = SC_PHONE3D_STYLE_IPHONE,
        .half_width = 71.85f / 2,
        .half_height = 150.01f / 2,
        .depth = 8.75f,
        .radius = 19.43f,
        .corner_power = 3.185f,
        .display_width = 66.57f, // 6.3" 1206x2622
        .display_height = 144.73f,
        .display_radius = 15.5f,
        .cutout_top = 7.99f, // the Dynamic Island
        .cutout_half_width = 20.76f / 2,
        .cutout_half_height = 6.07f / 2,
        .protrusion = 4.43f,
        .back_slope = 0.35f,
        .frame = {.specular = 1, .metal = true},
        .button = {.specular = 1, .metal = true},
        .ring = {.specular = 1, .metal = true},
        .antenna = {.specular = 0.40f, .metal = true},
        .groove = {.specular = 0.10f, .shininess = 8},
        .pale = {.specular = 0.40f, .metal = true},
        .color_count = 3,
        .colors = {
            {
                "cosmic-orange", "Cosmic Orange",
                {0.886f, 0.447f, 0.227f},
                {0.910f, 0.478f, 0.259f},
                {
                    {250, 149, 86},
                    {250, 149, 86},
                    {250, 145, 80},
                    {246, 132, 67},
                    {232, 114, 54},
                    {206, 100, 52},
                },
            },
            {
                "deep-blue", "Deep Blue",
                {0.220f, 0.243f, 0.314f},
                {0.243f, 0.267f, 0.345f},
                {
                    {63, 72, 88},
                    {63, 72, 88},
                    {65, 72, 90},
                    {61, 66, 81},
                    {49, 53, 64},
                    {35, 40, 45},
                },
            },
            {
                "silver", "Silver",
                {0.835f, 0.835f, 0.831f},
                {0.847f, 0.847f, 0.843f},
                {
                    {240, 240, 239},
                    {240, 240, 239},
                    {242, 242, 241},
                    {236, 236, 235},
                    {218, 218, 216},
                    {195, 195, 193},
                },
            },
        },
        .key_count = 5,
        .keys = {
            {1, 46.68f, 17.7f, 2.66f, 0.45f, SC_PHONE3D_POWER, false},
            // camera control
            {1, 89.85f, 17.1f, 3.03f, 0, SC_PHONE3D_BODY, false},
            // action button
            {-1, 30.83f, 6.9f, 2.66f, 0.45f, SC_PHONE3D_BODY, false},
            {-1, 42.83f, 11.2f, 2.66f, 0.45f, SC_PHONE3D_VOLUME_UP, false},
            {-1, 57.03f, 11.2f, 2.66f, 0.45f, SC_PHONE3D_VOLUME_DOWN, false},
        },
    },
};

int
sc_phone3d_model_find(const char *id) {
    for (int i = 0; i < SC_PHONE3D_MODEL_COUNT; ++i) {
        if (!strcmp(sc_phone3d_models[i].id, id)) {
            return i;
        }
    }
    return -1;
}

int
sc_phone3d_color_find(const struct sc_phone3d_model *model, const char *id) {
    for (int i = 0; i < model->color_count; ++i) {
        if (!strcmp(model->colors[i].id, id)) {
            return i;
        }
    }
    return -1;
}

static void
tint(struct sc_phone3d_material *material, const float rgb[3], float factor) {
    material->r = fminf(1, rgb[0] * factor);
    material->g = fminf(1, rgb[1] * factor);
    material->b = fminf(1, rgb[2] * factor);
}

void
sc_phone3d_model_paint(struct sc_phone3d_model *painted,
                       const struct sc_phone3d_model *model, int color) {
    assert(color >= 0 && color < model->color_count);
    const struct sc_phone3d_color *c = &model->colors[color];

    *painted = *model;
    tint(&painted->frame, c->frame, 1);
    tint(&painted->button, c->frame, 1);
    tint(&painted->ring, c->ring, 1);
    bool iphone = model->style == SC_PHONE3D_STYLE_IPHONE;
    tint(&painted->antenna, c->frame, iphone ? 1 : 0.84f);
    tint(&painted->groove, c->frame, 0.46f);
    tint(&painted->pale, c->frame, 1.38f);
    memcpy(painted->back_colors, c->back, sizeof(painted->back_colors));
}

float
sc_phone3d_model_light(float color, float diffuse, float white) {
    const float linear = 0.3f; // the darker tones are not compressed
    float v = fminf(color, 0.985f);
    if (v > linear) {
        v = linear - (1 - linear) * logf(1 - (v - linear) / (1 - linear));
    }
    v = v * diffuse + white;
    if (v > linear) {
        v = 1 - (1 - linear) * expf(-(v - linear) / (1 - linear));
    }
    return v;
}
