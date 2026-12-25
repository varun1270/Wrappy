#include "phone3d_model.h"

#include <assert.h>
#include <math.h>
#include <string.h>

// The sizes of the iPhone are those of the drawing Apple publishes for the makers
// of accessories. The body and display sizes of the other phones are the
// published ones, their details and all the colors are measured on the pictures
// of their makers.
//
// So are the size and the position of the cutouts of the front cameras. The one
// of the Pixel is from the emulator skin of the Pixel 9 Pro, which has the same
// body and display.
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
        .cutout_top = 6.26f,
        .cutout_half_width = 1.97f,
        .cutout_half_height = 1.97f,
        .front_lens = {
            .rim_radius = 1.28f,
            .rim = 0.06f,
            .radius = 0.75f,
            .color = {0.03f, 0.03f, 0.06f},
            .glints = {
                {-0.27f, -0.26f, 0.32f, {0.45f, 0.58f, 0.78f}},
                {0.30f, 0.33f, 0.28f, {0.28f, 0.26f, 0.62f}},
            },
        },
        .protrusion = 4.55f,
        .s_pen = true,
        .back_slope = 0.61f,
        .frame = {.specular = 0.25f, .metal = true},
        .button = {.specular = 0.25f, .metal = true},
        .ring = {.specular = 0.60f, .metal = true},
        .antenna = {.specular = 0.20f, .metal = true},
        .groove = {.specular = 0.10f, .shininess = 8},
        .pale = {.specular = 0.40f, .metal = true},
        .color_count = 6,
        .colors = {
            {
                .id = "cobalt-violet",
                .name = "Cobalt Violet",
                .frame = {0.545f, 0.541f, 0.635f},
                .ring = {0.588f, 0.584f, 0.682f},
                .back = {
                    {173, 175, 200},
                    {151, 152, 177},
                    {109, 109, 134},
                    {73, 74, 98},
                    {53, 53, 78},
                    {44, 47, 72},
                },
            },
            {
                .id = "black",
                .name = "Black",
                .frame = {0.349f, 0.357f, 0.365f},
                .ring = {0.361f, 0.373f, 0.388f},
                .back = {
                    {109, 113, 118},
                    {94, 98, 103},
                    {66, 70, 76},
                    {43, 47, 52},
                    {30, 33, 39},
                    {24, 29, 33},
                },
            },
            {
                .id = "white",
                .name = "White",
                .frame = {0.812f, 0.812f, 0.820f},
                .ring = {0.910f, 0.910f, 0.922f},
                .back = {
                    {255, 255, 255},
                    {255, 255, 255},
                    {255, 255, 255},
                    {250, 251, 253},
                    {248, 247, 251},
                    {246, 245, 251},
                },
            },
            {
                .id = "sky-blue",
                .name = "Sky Blue",
                .frame = {0.812f, 0.855f, 0.894f},
                .ring = {0.871f, 0.914f, 0.953f},
                .back = {
                    {239, 247, 253},
                    {229, 239, 248},
                    {215, 227, 239},
                    {200, 218, 229},
                    {192, 212, 225},
                    {182, 212, 221},
                },
            },
            {
                .id = "silver-shadow",
                .name = "Silver Shadow",
                .frame = {0.769f, 0.776f, 0.780f},
                .ring = {0.816f, 0.824f, 0.831f},
                .back = {
                    {244, 246, 247},
                    {223, 225, 226},
                    {185, 187, 188},
                    {144, 146, 148},
                    {115, 117, 119},
                    {103, 105, 107},
                },
            },
            {
                .id = "pink-gold",
                .name = "Pink Gold",
                .frame = {0.933f, 0.886f, 0.859f},
                .ring = {0.965f, 0.922f, 0.890f},
                .back = {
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
            {1, 31.15f, 19.85f, 2.6f, 0.55f, SC_PHONE3D_VOLUME_UP, true, false},
            {1, 61.f, 12.9f, 2.6f, 0.55f, SC_PHONE3D_POWER, false, false},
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
        .cutout_top = 8.31f,
        .cutout_half_width = 2.36f,
        .cutout_half_height = 2.36f,
        .front_lens = {
            .rim_radius = 1.20f,
            .rim = 0.07f,
            .radius = 0.85f,
            .color = {0.05f, 0.06f, 0.14f},
            .glints = {
                {-0.32f, -0.30f, 0.34f, {0.42f, 0.52f, 0.74f}},
                {0.34f, 0.34f, 0.28f, {0.20f, 0.26f, 0.50f}},
            },
        },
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
                .id = "moonstone",
                .name = "Moonstone",
                .frame = {0.784f, 0.812f, 0.875f},
                .ring = {0.659f, 0.682f, 0.737f},
                .back = {
                    {153, 159, 174},
                    {143, 149, 164},
                    {129, 135, 152},
                    {114, 120, 137},
                    {104, 110, 127},
                    {98, 104, 122},
                },
            },
            {
                .id = "obsidian",
                .name = "Obsidian",
                .frame = {0.596f, 0.616f, 0.616f},
                .ring = {0.502f, 0.518f, 0.518f},
                .back = {
                    {98, 102, 102},
                    {85, 89, 89},
                    {69, 73, 73},
                    {50, 54, 54},
                    {37, 41, 41},
                    {30, 34, 34},
                },
            },
            {
                .id = "porcelain",
                .name = "Porcelain",
                .frame = {0.890f, 0.851f, 0.796f},
                .ring = {0.922f, 0.875f, 0.812f},
                .back = {
                    {254, 249, 240},
                    {249, 244, 236},
                    {242, 237, 231},
                    {235, 230, 224},
                    {230, 225, 220},
                    {227, 222, 218},
                },
            },
            {
                .id = "jade",
                .name = "Jade",
                .frame = {0.898f, 0.859f, 0.776f},
                .ring = {0.875f, 0.827f, 0.753f},
                .back = {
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
            {1, 42.5f, 13.f, 2.4f, 0.45f, SC_PHONE3D_POWER, false, false},
            {1, 61.5f, 21.5f, 2.4f, 0.45f, SC_PHONE3D_VOLUME_UP, true, false},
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
        .front_lens = {
            .rim_radius = 1.30f,
            .rim = 0.05f,
            .radius = 1.12f,
            .color = {0.05f, 0.06f, 0.14f},
            .glints = {
                {-0.38f, -0.36f, 0.36f, {0.30f, 0.36f, 0.62f}},
                {0.42f, 0.40f, 0.30f, {0.18f, 0.20f, 0.42f}},
            },
        },
        .protrusion = 4.43f,
        .back_slope = 0.35f,
        .frame = {.specular = 1, .metal = true},
        .button = {.specular = 1, .metal = true},
        .ring = {.specular = 0.75f, .metal = true},
        .antenna = {.specular = 0.15f, .metal = true},
        .groove = {.specular = 0.10f, .shininess = 8},
        .pale = {.specular = 0.40f, .metal = true},
        .color_count = 3,
        .colors = {
            {
                .id = "cosmic-orange",
                .name = "Cosmic Orange",
                .frame = {0.886f, 0.447f, 0.227f},
                .ring = {0.941f, 0.600f, 0.361f},
                .back = {
                    {250, 149, 86},
                    {250, 149, 86},
                    {250, 145, 80},
                    {246, 132, 67},
                    {232, 114, 54},
                    {206, 100, 52},
                },
            },
            {
                .id = "deep-blue",
                .name = "Deep Blue",
                .frame = {0.220f, 0.243f, 0.314f},
                .ring = {0.333f, 0.357f, 0.451f},
                .back = {
                    {63, 72, 88},
                    {63, 72, 88},
                    {65, 72, 90},
                    {61, 66, 81},
                    {49, 53, 64},
                    {35, 40, 45},
                },
            },
            {
                .id = "silver",
                .name = "Silver",
                .frame = {0.805f, 0.805f, 0.800f},
                .ring = {0.824f, 0.824f, 0.820f},
                .back = {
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
            {1, 46.68f, 17.7f, 2.66f, 0.45f, SC_PHONE3D_POWER, false, false},
            // camera control
            {1, 89.85f, 17.1f, 3.03f, 0, SC_PHONE3D_BODY, false, false},
            // action button
            {-1, 30.83f, 6.9f, 2.66f, 0.45f, SC_PHONE3D_BODY, false, false},
            {-1, 42.83f, 11.2f, 2.66f, 0.45f, SC_PHONE3D_VOLUME_UP, false, false},
            {-1, 57.03f, 11.2f, 2.66f, 0.45f, SC_PHONE3D_VOLUME_DOWN, false, false},
        },
    },
    {
        .id = "nothing-phone-3",
        .name = "Nothing Phone (3)",
        .style = SC_PHONE3D_STYLE_NOTHING,
        .half_width = 75.59f / 2,
        .half_height = 160.6f / 2,
        .depth = 8.99f,
        .radius = 10.f,
        .corner_power = 2.f,
        .display_width = 69.5f, // 6.67" 1260x2800
        .display_height = 154.4f,
        .display_radius = 7.4f,
        .cutout_top = 7.27f,
        .cutout_half_width = 1.93f,
        .cutout_half_height = 1.93f,
        .front_lens = {
            .rim_radius = 0.97f,
            .rim = 0.09f,
            .radius = 0.54f,
            .color = {0.24f, 0.25f, 0.50f},
            .glints = {
                {0, -0.40f, 0.25f, {0.92f, 0.90f, 0.95f}},
                {0.28f, 0.33f, 0.20f, {0.95f, 0.90f, 0.88f}},
            },
        },
        .protrusion = 2.9f,
        .back_slope = 0.f,
        .frame = {.specular = 0.30f, .metal = true},
        .button = {.specular = 0.30f, .metal = true},
        .ring = {.specular = 0.40f, .metal = true},
        .antenna = {.specular = 0.15f, .metal = true},
        .pale = {.specular = 0.40f, .metal = true},
        .accent = {.specular = 0.30f, .metal = true},
        .groove = {.specular = 0.10f, .shininess = 8},
        .color_count = 2,
        .colors = {
            {
                .id = "white",
                .name = "White",
                .frame = {0.860f, 0.860f, 0.860f},
                .ring = {0.090f, 0.090f, 0.095f},
                .back = {
                    {235, 233, 234},
                    {235, 233, 234},
                    {235, 233, 234},
                    {235, 233, 234},
                    {235, 233, 234},
                    {235, 233, 234},
                },
            },
            {
                .id = "black",
                .name = "Black",
                .frame = {0.270f, 0.267f, 0.290f},
                .ring = {0.090f, 0.090f, 0.095f},
                .back = {
                    {44, 43, 48},
                    {44, 43, 48},
                    {44, 43, 48},
                    {44, 43, 48},
                    {44, 43, 48},
                    {44, 43, 48},
                },
            },
        },
        .key_count = 4,
        .keys = {
            {1, 60.5f, 12.5f, 2.6f, 0.55f, SC_PHONE3D_POWER, false, false},
            // Essential Key
            {1, 84.f, 9.5f, 2.6f, 0.55f, SC_PHONE3D_BODY, false, false},
            {-1, 52.7f, 12.3f, 2.6f, 0.55f, SC_PHONE3D_VOLUME_UP, false, false},
            {-1, 68.8f, 12.2f, 2.6f, 0.55f, SC_PHONE3D_VOLUME_DOWN, false, false},
        },
    },
    {
        .id = "xiaomi-15-ultra",
        .name = "Xiaomi 15 Ultra",
        .style = SC_PHONE3D_STYLE_XIAOMI,
        .half_width = 75.3f / 2,
        .half_height = 161.3f / 2,
        .depth = 9.35f,
        .radius = 8.9f,
        .corner_power = 2.15f,
        .display_width = 70.1f, // 6.73" 1440x3200
        .display_height = 155.9f,
        .display_radius = 6.6f,
        .cutout_top = 7.10f,
        .cutout_half_width = 1.79f,
        .cutout_half_height = 1.79f,
        .front_lens = {
            .rim_radius = 0.85f,
            .rim = 0.20f,
            .radius = 0.77f,
            .color = {0.10f, 0.10f, 0.11f},
            .glints = {
                {0.41f, -0.31f, 0.30f, {0.80f, 0.68f, 0.88f}},
                {-0.37f, 0.41f, 0.30f, {0.85f, 0.80f, 0.85f}},
            },
        },
        .protrusion = 6.1f,
        .back_slope = 0.8f,
        .frame = {.specular = 0.45f, .metal = true},
        .button = {.specular = 0.45f, .metal = true},
        .ring = {.specular = 0.60f, .metal = true},
        .antenna = {.specular = 0.15f, .metal = true},
        .pale = {.specular = 0.40f, .metal = true},
        .accent = {.specular = 0.30f, .metal = true},
        .groove = {.specular = 0.10f, .shininess = 8},
        .color_count = 3,
        .colors = {
            {
                .id = "silver-chrome",
                .name = "Silver Chrome",
                .frame = {0.700f, 0.710f, 0.740f},
                .ring = {0.800f, 0.810f, 0.830f},
                .back = {
                    {95, 98, 104},
                    {66, 69, 75},
                    {46, 49, 55},
                    {20, 23, 29},
                    {11, 14, 20},
                    {5, 8, 14},
                },
                .finish = SC_PHONE3D_FINISH_LEATHER,
                .accent = {0.800f, 0.810f, 0.830f},
                .depth = 9.48f,
            },
            {
                .id = "white",
                .name = "White",
                .frame = {0.740f, 0.740f, 0.760f},
                .ring = {0.800f, 0.800f, 0.810f},
                .back = {
                    {241, 241, 244},
                    {231, 231, 234},
                    {216, 216, 219},
                    {196, 196, 199},
                    {185, 185, 188},
                    {177, 177, 180},
                },
                .finish = SC_PHONE3D_FINISH_SILK,
                .accent = {0.720f, 0.720f, 0.730f},
            },
            {
                .id = "black",
                .name = "Black",
                .frame = {0.250f, 0.250f, 0.270f},
                .ring = {0.370f, 0.370f, 0.385f},
                .back = {
                    {60, 60, 63},
                    {46, 46, 49},
                    {30, 30, 33},
                    {19, 19, 22},
                    {9, 9, 12},
                    {5, 5, 8},
                },
                .finish = SC_PHONE3D_FINISH_PLAIN,
                .accent = {0.800f, 0.170f, 0.150f},
            },
        },
        .key_count = 2,
        .keys = {
            {1, 36.6f, 20.4f, 2.5f, 0.45f, SC_PHONE3D_VOLUME_UP, true, false},
            {1, 61.7f, 10.4f, 2.5f, 0.45f, SC_PHONE3D_POWER, false, false},
        },
    },
    {
        .id = "vivo-x300-ultra",
        .name = "vivo X300 Ultra",
        .style = SC_PHONE3D_STYLE_VIVO,
        .half_width = 76.81f / 2,
        .half_height = 162.98f / 2,
        .depth = 8.49f,
        .radius = 10.5f,
        .corner_power = 2.6f,
        .display_width = 71.7f, // 6.82" 1440x3168
        .display_height = 157.7f,
        .display_radius = 8.f,
        .cutout_top = 6.57f,
        .cutout_half_width = 2.20f,
        .cutout_half_height = 2.20f,
        .front_lens = {
            .rim_radius = 0.97f,
            .rim = 0.08f,
            .radius = 0.85f,
            .color = {0.06f, 0.07f, 0.08f},
            .glints = {
                {-0.35f, -0.11f, 0.36f, {0.50f, 0.85f, 0.88f}},
                {0.41f, 0.28f, 0.38f, {0.12f, 0.32f, 0.48f}},
            },
        },
        .protrusion = 7.65f,
        .back_slope = 1.87f,
        .frame = {.specular = 0.40f, .metal = true},
        .button = {.specular = 0.40f, .metal = true},
        .ring = {.specular = 0.50f, .metal = true},
        .antenna = {.specular = 0.15f, .metal = true},
        .pale = {.specular = 0.40f, .metal = true},
        .accent = {.specular = 0.30f, .metal = true},
        .groove = {.specular = 0.10f, .shininess = 8},
        .color_count = 3,
        .colors = {
            {
                .id = "steppe-green",
                .name = "Steppe Green",
                .frame = {0.820f, 0.840f, 0.785f},
                .ring = {0.855f, 0.870f, 0.820f},
                .back = {
                    {236, 243, 222},
                    {226, 234, 211},
                    {211, 219, 196},
                    {192, 200, 177},
                    {171, 180, 155},
                    {157, 166, 142},
                },
                .finish = SC_PHONE3D_FINISH_BAND,
            },
            {
                .id = "volcano-black",
                .name = "Volcano Black",
                .frame = {0.360f, 0.363f, 0.370f},
                .ring = {0.520f, 0.525f, 0.535f},
                .back = {
                    {112, 112, 114},
                    {94, 94, 96},
                    {73, 73, 75},
                    {58, 58, 60},
                    {45, 45, 47},
                    {38, 38, 40},
                },
                .finish = SC_PHONE3D_FINISH_PLAIN,
                .depth = 8.19f,
            },
            {
                .id = "alpine-white",
                .name = "Alpine White",
                .frame = {0.860f, 0.860f, 0.860f},
                .ring = {0.880f, 0.880f, 0.880f},
                .back = {
                    {253, 253, 253},
                    {252, 252, 252},
                    {248, 248, 248},
                    {217, 217, 217},
                    {188, 188, 188},
                    {176, 176, 176},
                },
                .finish = SC_PHONE3D_FINISH_RELIEF,
            },
        },
        .key_count = 2,
        .keys = {
            {1, 30.8f, 19.9f, 2.4f, 0.45f, SC_PHONE3D_VOLUME_UP, true, false},
            {1, 57.2f, 11.9f, 2.4f, 0.45f, SC_PHONE3D_POWER, false, false},
        },
    },
    {
        .id = "find-x9-ultra",
        .name = "OPPO Find X9 Ultra",
        .style = SC_PHONE3D_STYLE_OPPO,
        .half_width = 76.97f / 2,
        .half_height = 163.16f / 2,
        .depth = 8.65f,
        .radius = 9.2f,
        .corner_power = 2.25f,
        .display_width = 71.7f, // 6.82" 1440x3168
        .display_height = 157.7f,
        .display_radius = 7.f,
        .cutout_top = 6.55f,
        .cutout_half_width = 1.97f,
        .cutout_half_height = 1.97f,
        .front_lens = {
            .rim_radius = 1.34f,
            .rim = 0.06f,
            .radius = 0.78f,
            .color = {0.05f, 0.12f, 0.32f},
            .glints = {
                {-0.40f, -0.31f, 0.30f, {0.50f, 0.75f, 0.95f}},
                {0.34f, 0.39f, 0.28f, {0.25f, 0.55f, 0.70f}},
            },
        },
        .protrusion = 6.f,
        .back_slope = 0.8f,
        .frame = {.specular = 0.40f, .metal = true},
        .button = {.specular = 0.40f, .metal = true},
        .ring = {.specular = 0.50f, .metal = true},
        .antenna = {.specular = 0.15f, .metal = true},
        .pale = {.specular = 0.40f, .metal = true},
        .accent = {.specular = 0.30f, .metal = true},
        .groove = {.specular = 0.10f, .shininess = 8},
        .color_count = 2,
        .colors = {
            {
                .id = "tundra-umber",
                .name = "Tundra Umber",
                .frame = {0.442f, 0.405f, 0.367f},
                .ring = {0.627f, 0.566f, 0.480f},
                .back = {
                    {122, 111, 100},
                    {100, 91, 82},
                    {72, 65, 59},
                    {53, 48, 43},
                    {42, 38, 34},
                    {36, 33, 29},
                },
                .finish = SC_PHONE3D_FINISH_LEATHER,
                .accent = {0.920f, 0.500f, 0.280f},
                .depth = 9.10f,
            },
            {
                .id = "canyon-orange",
                .name = "Canyon Orange",
                .frame = {0.920f, 0.560f, 0.360f},
                .ring = {0.980f, 0.640f, 0.440f},
                .back = {
                    {255, 215, 186},
                    {255, 199, 163},
                    {255, 172, 119},
                    {249, 143, 90},
                    {222, 101, 63},
                    {213, 94, 58},
                },
                .finish = SC_PHONE3D_FINISH_BRUSHED,
                .accent = {0.930f, 0.400f, 0.180f},
            },
        },
        .key_count = 4,
        .keys = {
            {1, 30.8f, 20.f, 2.3f, 0.45f, SC_PHONE3D_VOLUME_UP, true, false},
            {1, 57.1f, 10.1f, 2.3f, 0.45f, SC_PHONE3D_POWER, false, false},
            // Quick Button
            {1, 106.f, 19.f, 2.9f, 0, SC_PHONE3D_BODY, false, true},
            // Snap Key
            {-1, 36.5f, 8.f, 2.3f, 0.45f, SC_PHONE3D_BODY, false, false},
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
    if (model->style == SC_PHONE3D_STYLE_IPHONE) {
        // a lighter plastic
        painted->antenna.r = sc_phone3d_model_light(c->frame[0], 1, 0.06f);
        painted->antenna.g = sc_phone3d_model_light(c->frame[1], 1, 0.06f);
        painted->antenna.b = sc_phone3d_model_light(c->frame[2], 1, 0.06f);
    } else if (model->style == SC_PHONE3D_STYLE_NOTHING) {
        // white plastic on the white one, black plastic on the black one
        tint(&painted->antenna, c->frame, c->frame[0] > 0.5f ? 1.08f : 0.55f);
    } else {
        tint(&painted->antenna, c->frame, 0.9f);
    }
    tint(&painted->groove, c->frame, 0.46f);
    tint(&painted->pale, c->frame, 1.38f);
    tint(&painted->accent, c->accent, 1);
    painted->finish = c->finish;
    if (c->depth) {
        painted->depth = c->depth;
    }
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
