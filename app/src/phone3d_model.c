#include "phone3d_model.h"

#include <assert.h>
#include <math.h>
#include <string.h>

// The body and display sizes are the published ones; the details are measured
// from photos
const struct sc_phone3d_model sc_phone3d_models[SC_PHONE3D_MODEL_COUNT] = {
    {
        .id = "s26-ultra",
        .name = "Galaxy S26 Ultra",
        .style = SC_PHONE3D_STYLE_GALAXY,
        .half_width = 78.1f / 2,
        .half_height = 163.6f / 2,
        .depth = 7.9f,
        .radius = 10.8f,
        .display_width = 73.4f, // 6.9" 1440x3120
        .display_height = 159.0f,
        .display_radius = 8.6f,
        .protrusion = 4.4f,
        .s_pen = true,
        .frame = {.specular = 0.28f, .shininess = 18, .metal = true},
        .button = {.specular = 0.32f, .shininess = 18, .metal = true},
        .ring = {.specular = 0.45f, .shininess = 36, .metal = true},
        .antenna = {.specular = 0.20f, .shininess = 18, .metal = true},
        .groove = {.specular = 0.10f, .shininess = 8},
        .pale = {.specular = 0.30f, .shininess = 20},
        .color_count = 6,
        .colors = {
            {
                "cobalt-violet", "Cobalt Violet",
                {0.43f, 0.43f, 0.55f},
                {0.47f, 0.46f, 0.61f},
                {
                    {180, 179, 209},
                    {162, 160, 191},
                    {112, 110, 141},
                    {77, 76, 104},
                    {59, 59, 85},
                    {49, 49, 74},
                },
            },
            {
                "black", "Black",
                {0.19f, 0.19f, 0.21f},
                {0.24f, 0.24f, 0.27f},
                {
                    {74, 74, 80},
                    {67, 67, 72},
                    {47, 47, 52},
                    {33, 33, 37},
                    {26, 26, 30},
                    {22, 22, 26},
                },
            },
            {
                "white", "White",
                {0.80f, 0.80f, 0.81f},
                {0.84f, 0.84f, 0.86f},
                {
                    {246, 246, 245},
                    {239, 239, 239},
                    {220, 220, 222},
                    {206, 206, 209},
                    {200, 200, 204},
                    {196, 196, 200},
                },
            },
            {
                "sky-blue", "Sky Blue",
                {0.55f, 0.68f, 0.80f},
                {0.60f, 0.73f, 0.86f},
                {
                    {198, 220, 238},
                    {186, 209, 229},
                    {153, 179, 206},
                    {130, 158, 189},
                    {119, 148, 181},
                    {112, 142, 176},
                },
            },
            {
                "silver-shadow", "Silver Shadow",
                {0.55f, 0.56f, 0.59f},
                {0.61f, 0.62f, 0.66f},
                {
                    {190, 192, 198},
                    {177, 180, 186},
                    {143, 146, 153},
                    {119, 122, 130},
                    {107, 110, 119},
                    {100, 103, 112},
                },
            },
            {
                "pink-gold", "Pink Gold",
                {0.80f, 0.62f, 0.55f},
                {0.86f, 0.68f, 0.60f},
                {
                    {242, 212, 200},
                    {232, 201, 189},
                    {206, 170, 159},
                    {187, 149, 138},
                    {178, 138, 128},
                    {172, 132, 122},
                },
            },
        },
        .key_count = 2,
        .keys = {
            {1, 30.2f, 20.4f, SC_PHONE3D_VOLUME_UP, true},
            {1, 59.8f, 14.f, SC_PHONE3D_POWER, false},
        },
    },
    {
        .id = "pixel-10-pro",
        .name = "Pixel 10 Pro",
        .style = SC_PHONE3D_STYLE_PIXEL,
        .half_width = 72.0f / 2,
        .half_height = 152.8f / 2,
        .depth = 8.6f,
        .radius = 12.f,
        .display_width = 67.6f, // 6.3" 1280x2856
        .display_height = 148.4f,
        .display_radius = 9.6f,
        .protrusion = 3.8f,
        .frame = {.specular = 0.40f, .shininess = 30, .metal = true},
        .button = {.specular = 0.45f, .shininess = 30, .metal = true},
        .ring = {.specular = 0.45f, .shininess = 36, .metal = true},
        .antenna = {.specular = 0.20f, .shininess = 18, .metal = true},
        .groove = {.specular = 0.10f, .shininess = 8},
        .pale = {.specular = 0.30f, .shininess = 20},
        .color_count = 4,
        .colors = {
            {
                "moonstone", "Moonstone",
                {0.45f, 0.51f, 0.61f},
                {0.50f, 0.56f, 0.66f},
                {
                    {154, 167, 190},
                    {140, 153, 176},
                    {122, 135, 159},
                    {108, 121, 145},
                    {97, 109, 133},
                    {88, 100, 123},
                },
            },
            {
                "obsidian", "Obsidian",
                {0.23f, 0.24f, 0.26f},
                {0.28f, 0.29f, 0.31f},
                {
                    {80, 82, 87},
                    {74, 75, 80},
                    {56, 58, 62},
                    {44, 45, 49},
                    {38, 39, 43},
                    {34, 35, 39},
                },
            },
            {
                "porcelain", "Porcelain",
                {0.82f, 0.78f, 0.69f},
                {0.86f, 0.82f, 0.73f},
                {
                    {240, 236, 227},
                    {235, 231, 222},
                    {221, 217, 207},
                    {212, 207, 196},
                    {207, 202, 191},
                    {204, 199, 188},
                },
            },
            {
                "jade", "Jade",
                {0.79f, 0.72f, 0.52f},
                {0.84f, 0.77f, 0.57f},
                {
                    {198, 210, 188},
                    {190, 202, 180},
                    {167, 181, 158},
                    {151, 167, 142},
                    {143, 159, 135},
                    {138, 155, 130},
                },
            },
        },
        .key_count = 2,
        .keys = {
            {1, 36.f, 12.f, SC_PHONE3D_POWER, false},
            {1, 55.f, 22.f, SC_PHONE3D_VOLUME_UP, true},
        },
    },
    {
        .id = "iphone-17-pro",
        .name = "iPhone 17 Pro",
        .style = SC_PHONE3D_STYLE_IPHONE,
        .half_width = 71.9f / 2,
        .half_height = 150.0f / 2,
        .depth = 8.75f,
        .radius = 12.6f,
        .display_width = 67.0f, // 6.3" 1206x2622
        .display_height = 145.6f,
        .display_radius = 10.2f,
        .protrusion = 5.0f,
        .frame = {.specular = 0.22f, .shininess = 14, .metal = true},
        .button = {.specular = 0.26f, .shininess = 14, .metal = true},
        .ring = {.specular = 0.35f, .shininess = 24, .metal = true},
        .antenna = {.specular = 0.20f, .shininess = 18, .metal = true},
        .groove = {.specular = 0.10f, .shininess = 8},
        .pale = {.specular = 0.30f, .shininess = 20},
        .color_count = 3,
        .colors = {
            {
                "cosmic-orange", "Cosmic Orange",
                {0.86f, 0.43f, 0.19f},
                {0.88f, 0.46f, 0.22f},
                {
                    {240, 138, 70},
                    {233, 128, 62},
                    {224, 117, 55},
                    {214, 108, 49},
                    {204, 100, 44},
                    {194, 93, 40},
                },
            },
            {
                "deep-blue", "Deep Blue",
                {0.18f, 0.25f, 0.41f},
                {0.22f, 0.30f, 0.47f},
                {
                    {64, 82, 122},
                    {59, 76, 114},
                    {45, 59, 93},
                    {36, 47, 78},
                    {31, 42, 70},
                    {28, 38, 66},
                },
            },
            {
                "silver", "Silver",
                {0.80f, 0.81f, 0.83f},
                {0.84f, 0.85f, 0.87f},
                {
                    {238, 239, 241},
                    {232, 233, 235},
                    {215, 217, 220},
                    {203, 205, 209},
                    {198, 199, 204},
                    {194, 196, 201},
                },
            },
        },
        .key_count = 5,
        .keys = {
            {1, 46.f, 18.f, SC_PHONE3D_POWER, false},
            {1, 96.f, 17.f, SC_PHONE3D_BODY, false}, // camera control
            {-1, 29.f, 7.5f, SC_PHONE3D_BODY, false}, // action button
            {-1, 43.f, 12.f, SC_PHONE3D_VOLUME_UP, false},
            {-1, 58.f, 12.f, SC_PHONE3D_VOLUME_DOWN, false},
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
    tint(&painted->antenna, c->frame, 0.84f);
    tint(&painted->groove, c->frame, 0.46f);
    tint(&painted->pale, c->frame, 1.38f);
    memcpy(painted->back_colors, c->back, sizeof(painted->back_colors));
}
