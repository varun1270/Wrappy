#include "phone3d_ui.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "annotations.h"
#include "text_image.h"
#include "util/log.h"

#define PI 3.14159265f

// lengths in millimeters
#define BUTTON_SIZE 8.8f
#define BUTTON_GAP 1.f
#define CAPSULE_PADDING 1.4f
#define CAPSULE_GAP 3.2f
#define SHEET_WIDTH 74.f
#define SHEET_HEIGHT 48.f
#define SHEET_HEIGHT_COLORS 60.f // with the colors of the phone
#define SHEET_BOTTOM 7.f // above the bottom of the window
#define CARD_WIDTH 14.f
#define CARD_HEIGHT 24.f
#define CARD_GAP 2.6f
#define CARDS_TOP 16.f // below the top of the sheet
#define SWATCH_SIZE 5.6f
#define SWATCH_GAP 3.f
#define SWATCHES_CENTER 46.5f // below the top of the sheet
#define CAPTION_CENTER 54.f
#define ROWS_TOP 14.f // below the top of the sheet
#define ROW_HEIGHT 7.4f
#define FOLDER_BUTTON_HEIGHT 7.4f
#define SHEET_PADDING 5.5f
#define SLIDER_HEIGHT 9.f
#define SLIDER_LABEL 12.f // width of the name, and of the angle
#define PREVIEW_WIDTH 20.f
#define OPTION_ROWS 4 // the last one being the backgrounds
#define OPTION_ROW_HEIGHT 8.6f
#define OPTION_HEIGHT 6.8f
#define OPTION_GAP 1.2f
#define LIST_HEIGHT 104.f // at most
#define LIST_ROW_HEIGHT 9.6f
// the grid of tools
#define TILE_HEIGHT 16.4f
#define TILE_COLUMNS 3
#define TILE_COLUMNS_LANDSCAPE 5
#define TILE_SHEET_WIDTH_LANDSCAPE 118.f
#define LIST_SEARCH_HEIGHT 7.2f
#define LIST_IMAGE_SIZE 46.f
#define LIST_PROGRESS_HEIGHT 8.f
#define BAR_ROW_HEIGHT 7.8f
#define BAR_PADDING 1.4f
#define STATUS_HEIGHT 9.6f

// durations in milliseconds
#define OPEN_DURATION 260
#define CARD_DELAY 35
#define TILE_DELAY 14
#define TURN_DURATION 460
#define GLOW_DURATION 130
#define TOAST_DURATION 3500
#define TOAST_FADE 220

// the view of the phone while trying things on
#define TRY_ON_YAW (PI - 0.42f)
#define TRY_ON_PITCH 0.05f

// identifiers of what is under the pointer
enum {
    HIT_NONE = -1,
    HIT_DOCK, // the background of the dock
    HIT_SHEET, // the background of the sheet
    HIT_CLOSE_SHEET,
    HIT_BUTTON, // + enum button
    HIT_SWATCH = 20, // + color
    HIT_ROW = 40, // + enum sc_phone3d_toggle
    HIT_OPEN_CAPTURES = 60,
    HIT_CHOOSE_CAPTURES,
    HIT_TOAST,
    HIT_SLIDER = 70, // + enum slider
    HIT_VIEW = 80, // + index in VIEWS
    HIT_OPTION = 85, // + index in OPTIONS
    HIT_BACKGROUND = 93, // + index in sc_showcase_backgrounds
    HIT_RECORD_SHOWCASE = 100,
    HIT_CARD = 101, // + card
    HIT_LIST = 100000, // the lowest identifier in a list
    HIT_LIST_BACK = HIT_LIST,
    HIT_LIST_CANCEL,
    HIT_LIST_BUTTON, // + index of the button
    HIT_BAR = 150000, // its background
    HIT_BAR_BUTTON, // + index of the button
    HIT_BAR_COLOR = HIT_BAR_BUTTON + SC_PHONE3D_BAR_BUTTONS,
    HIT_LIST_ITEM = 200000, // + 2 * index of the item, + 1 for its button
};

enum button {
    BUTTON_MODELS,
    BUTTON_SKINS,
    BUTTON_FLIP,
    BUTTON_TILT,
    BUTTON_SCREENSHOT,
    BUTTON_RECORD,
    BUTTON_SHOWCASE,
    BUTTON_BACK,
    BUTTON_HOME,
    BUTTON_APP_SWITCH,
    BUTTON_ROTATE,
    BUTTON_TOOLS,
    BUTTON_SETTINGS,
    BUTTON_MOVE,
    BUTTON_FULLSCREEN,
    BUTTON_CLOSE,
    BUTTON_COUNT,
};

static_assert(BUTTON_COUNT == SC_PHONE3D_DOCK_BUTTONS, "buttons");

// the buttons are grouped in capsules
#define GROUP_COUNT 4
static const int BUTTON_GROUPS[BUTTON_COUNT] = {
    0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3,
};

static const char *const BUTTON_LABELS[BUTTON_COUNT] = {
    "Phones", "Skins", "Flip", "Tilt", "Screenshot", "Record", "Showcase",
    "Back", "Home", "Recents", "Landscape", "Tools", "Settings", "Move",
    "Full screen", "Close",
};

// the angles of the phone
enum slider {
    SLIDER_YAW,
    SLIDER_PITCH,
    SLIDER_COUNT,
};

static const struct {
    const char *name;
    float max; // from -max to max
} SLIDERS[SLIDER_COUNT] = {
    [SLIDER_YAW] = {"Turn", PI},
    [SLIDER_PITCH] = {"Tilt", PI / 2},
};

static const struct {
    const char *name;
    float yaw;
    float pitch;
} VIEWS[] = {
    {"Front", 0, 0},
    {"Left", -0.6f, 0.12f},
    {"Right", 0.6f, 0.12f},
    {"Back", PI, 0},
};

// the choices of the showcase, in rows
static const struct {
    int row;
    int column;
    int columns; // in this row
    enum sc_phone3d_action_type action;
    int value;
} OPTIONS[] = {
    {0, 0, 3, SC_PHONE3D_ACTION_SHOWCASE_SHAPE, SC_SHOWCASE_SHAPE_TALL},
    {0, 1, 3, SC_PHONE3D_ACTION_SHOWCASE_SHAPE, SC_SHOWCASE_SHAPE_SQUARE},
    {0, 2, 3, SC_PHONE3D_ACTION_SHOWCASE_SHAPE, SC_SHOWCASE_SHAPE_WIDE},
    {1, 0, 3, SC_PHONE3D_ACTION_SHOWCASE_MOTION, SC_SHOWCASE_MOTION_STILL},
    {1, 1, 3, SC_PHONE3D_ACTION_SHOWCASE_MOTION, SC_SHOWCASE_MOTION_SWAY},
    {1, 2, 3, SC_PHONE3D_ACTION_SHOWCASE_MOTION, SC_SHOWCASE_MOTION_SPIN},
    {2, 0, 2, SC_PHONE3D_ACTION_SHOWCASE_TAPS, 1},
    {2, 1, 2, SC_PHONE3D_ACTION_SHOWCASE_TAPS, 0},
};

static_assert(HIT_OPTION + ARRAY_LEN(OPTIONS) <= HIT_BACKGROUND, "options");
static_assert(HIT_BACKGROUND + SC_SHOWCASE_BACKGROUND_COUNT
                <= HIT_RECORD_SHOWCASE, "backgrounds");

// A minimal stroke font: each glyph is a list of polylines, each point being
// two digits, x from 0 to 4 and y from 0 (top) to 6
static const struct {
    char c;
    const char *strokes;
} GLYPHS[] = {
    {'A', "06 02 20 42 46|04 44"},
    {'B', "06 00 30 41 42 33 03|33 44 45 36 06"},
    {'C', "41 30 10 01 05 16 36 45"},
    {'D', "06 00 20 42 44 26 06"},
    {'E', "40 00 06 46|03 33"},
    {'F', "40 00 06|03 33"},
    {'G', "41 30 10 01 05 16 36 45 43 23"},
    {'H', "00 06|40 46|03 43"},
    {'I', "10 30|20 26|16 36"},
    {'J', "30 35 26 16 05"},
    {'K', "00 06|40 03 46"},
    {'L', "00 06 46"},
    {'M', "06 00 23 40 46"},
    {'N', "06 00 46 40"},
    {'O', "10 30 41 45 36 16 05 01 10"},
    {'P', "06 00 30 41 42 33 03"},
    {'Q', "10 30 41 45 36 16 05 01 10|24 46"},
    {'R', "06 00 30 41 42 33 03|23 46"},
    {'S', "41 30 10 01 02 13 33 44 45 36 16 05"},
    {'T', "00 40|20 26"},
    {'U', "00 05 16 36 45 40"},
    {'V', "00 26 40"},
    {'W', "00 16 23 36 40"},
    {'X', "00 46|40 06"},
    {'Y', "00 23 40|23 26"},
    {'Z', "00 40 06 46"},
    {'0', "10 30 41 45 36 16 05 01 10|14 32"},
    {'1', "11 20 26|16 36"},
    {'2', "01 10 30 41 42 06 46"},
    {'3', "00 40 23 33 44 45 36 16 05"},
    {'4', "36 30 04 44"},
    {'5', "40 00 02 32 43 45 36 06"},
    {'6', "30 12 04 05 16 36 45 44 33 04"},
    {'7', "00 40 16"},
    {'8', "10 30 41 42 33 13 02 01 10|13 04 05 16 36 45 44 33"},
    {'9', "42 13 02 01 10 30 41 42 34 16"},
    {'-', "13 33"},
    {'_', "06 46"},
    {'.', "25 26"},
    {':', "21 22|24 25"},
    {'+', "21 25|03 43"},
    {'(', "30 21 25 36"},
    {')', "10 21 25 16"},
};

static inline SDL_FColor
rgba(float r, float g, float b, float a) {
    SDL_FColor color = {r, g, b, a};
    return color;
}

static inline SDL_FColor
fade(SDL_FColor color, float alpha) {
    color.a *= alpha;
    return color;
}

static inline SDL_FColor
blend(SDL_FColor a, SDL_FColor b, float t) {
    return rgba(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t,
                a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t);
}

static inline float
clamp01(float v) {
    return fminf(1, fmaxf(0, v));
}

static inline float
ease_out(float t) {
    float r = 1 - clamp01(t);
    return 1 - r * r * r;
}

static inline float
ease_in_out(float t) {
    t = clamp01(t);
    return t < 0.5f ? 4 * t * t * t : 1 - 4 * (1 - t) * (1 - t) * (1 - t);
}

#define CORNER_POINTS 16
#define RECT_POINTS (4 * (CORNER_POINTS + 1))
#define MAX_POLYGON RECT_POINTS

struct paint {
    SDL_FColor top;
    SDL_FColor bottom;
    float soft; // width of the fading edge, in pixels
    SDL_Texture *texture;
    SDL_FRect map; // the rectangle of the screen covered by uv
    SDL_FRect uv;
};

static struct paint
solid(SDL_FColor color) {
    struct paint paint = {.top = color, .bottom = color, .soft = 1};
    return paint;
}

static struct paint
gradient(SDL_FColor top, SDL_FColor bottom) {
    struct paint paint = {.top = top, .bottom = bottom, .soft = 1};
    return paint;
}

// a convex polygon, with a soft edge
static void
fill_polygon(SDL_Renderer *renderer, const SDL_FPoint *points, int count,
             const struct paint *paint) {
    assert(count >= 3 && count <= MAX_POLYGON);

    float cx = 0;
    float cy = 0;
    float min_y = points[0].y;
    float max_y = points[0].y;
    for (int i = 0; i < count; ++i) {
        cx += points[i].x / count;
        cy += points[i].y / count;
        min_y = fminf(min_y, points[i].y);
        max_y = fmaxf(max_y, points[i].y);
    }

    SDL_Vertex vertices[2 * MAX_POLYGON + 1];
    float half = paint->soft / 2;
    for (int i = 0; i <= 2 * count; ++i) {
        SDL_Vertex *v = &vertices[i];
        if (i == 2 * count) {
            v->position.x = cx;
            v->position.y = cy;
        } else {
            SDL_FPoint p = points[i % count];
            float dx = p.x - cx;
            float dy = p.y - cy;
            float len = fmaxf(0.001f, hypotf(dx, dy));
            float offset = i < count ? -fminf(half, len) : half;
            v->position.x = p.x + offset * dx / len;
            v->position.y = p.y + offset * dy / len;
        }

        float t = max_y > min_y
                ? clamp01((v->position.y - min_y) / (max_y - min_y)) : 0;
        v->color = blend(paint->top, paint->bottom, t);
        if (i >= count && i < 2 * count) {
            v->color.a = 0;
        }

        v->tex_coord.x = 0;
        v->tex_coord.y = 0;
        if (paint->texture) {
            float s = (v->position.x - paint->map.x) / paint->map.w;
            float u = (v->position.y - paint->map.y) / paint->map.h;
            v->tex_coord.x = paint->uv.x + paint->uv.w * clamp01(s);
            v->tex_coord.y = paint->uv.y + paint->uv.h * clamp01(u);
        }
    }

    int indices[9 * MAX_POLYGON];
    int n = 0;
    for (int i = 0; i < count; ++i) {
        int j = (i + 1) % count;
        indices[n++] = 2 * count;
        indices[n++] = i;
        indices[n++] = j;
        indices[n++] = i;
        indices[n++] = count + i;
        indices[n++] = count + j;
        indices[n++] = i;
        indices[n++] = count + j;
        indices[n++] = j;
    }

    if (!SDL_RenderGeometry(renderer, paint->texture, vertices, 2 * count + 1,
                            indices, n)) {
        LOGE("Could not render geometry: %s", SDL_GetError());
    }
}

static void
get_rounded_rect(const SDL_FRect *r, float radius, SDL_FPoint *points) {
    radius = fminf(radius, fminf(r->w, r->h) / 2);
    const float x[] = {r->x + r->w - radius, r->x + radius, r->x + radius,
                       r->x + r->w - radius};
    const float y[] = {r->y + r->h - radius, r->y + r->h - radius,
                       r->y + radius, r->y + radius};
    for (int c = 0; c < 4; ++c) {
        for (int i = 0; i <= CORNER_POINTS; ++i) {
            float a = PI / 2 * (c + (float) i / CORNER_POINTS);
            SDL_FPoint *p = &points[c * (CORNER_POINTS + 1) + i];
            p->x = x[c] + radius * cosf(a);
            p->y = y[c] + radius * sinf(a);
        }
    }
}

static void
paint_rect(SDL_Renderer *renderer, SDL_FRect r, float radius,
           const struct paint *paint) {
    SDL_FPoint points[RECT_POINTS];
    get_rounded_rect(&r, radius, points);
    fill_polygon(renderer, points, RECT_POINTS, paint);
}

static void
fill_rect(SDL_Renderer *renderer, SDL_FRect r, float radius,
          SDL_FColor color) {
    struct paint paint = solid(color);
    paint_rect(renderer, r, radius, &paint);
}

static void
draw_shadow(SDL_Renderer *renderer, SDL_FRect r, float radius, float offset,
            float soft, float alpha) {
    r.y += offset;
    struct paint paint = solid(rgba(0, 0, 0.02f, alpha));
    paint.soft = soft;
    paint_rect(renderer, r, radius, &paint);
}

// the outline of a rounded rectangle, going from top to bottom
static void
stroke_rect(SDL_Renderer *renderer, SDL_FRect r, float radius, float width,
            SDL_FColor top, SDL_FColor bottom) {
    SDL_FRect in = {r.x + width, r.y + width, r.w - 2 * width,
                    r.h - 2 * width};
    SDL_FPoint outer[RECT_POINTS];
    SDL_FPoint inner[RECT_POINTS];
    get_rounded_rect(&r, radius, outer);
    get_rounded_rect(&in, radius - width, inner);

    SDL_Vertex vertices[2 * RECT_POINTS];
    int indices[6 * RECT_POINTS];
    int n = 0;
    for (int i = 0; i < RECT_POINTS; ++i) {
        const SDL_FPoint p[] = {outer[i], inner[i]};
        for (int k = 0; k < 2; ++k) {
            SDL_Vertex *v = &vertices[2 * i + k];
            v->position = p[k];
            v->color = blend(top, bottom, clamp01((p[k].y - r.y) / r.h));
            v->tex_coord.x = 0;
            v->tex_coord.y = 0;
        }
        int a = 2 * i;
        int b = 2 * ((i + 1) % RECT_POINTS);
        indices[n++] = a;
        indices[n++] = a + 1;
        indices[n++] = b;
        indices[n++] = b;
        indices[n++] = a + 1;
        indices[n++] = b + 1;
    }
    if (!SDL_RenderGeometry(renderer, NULL, vertices, 2 * RECT_POINTS,
                            indices, n)) {
        LOGE("Could not render geometry: %s", SDL_GetError());
    }
}

// a pane of dark glass, floating over what is behind
static void
draw_glass(SDL_Renderer *renderer, SDL_FRect r, float radius, float u,
           float alpha) {
    draw_shadow(renderer, r, radius, 1.6f * u, 6 * u, 0.30f * alpha);
    struct paint body = gradient(rgba(0.17f, 0.17f, 0.21f, 0.90f * alpha),
                                 rgba(0.06f, 0.06f, 0.09f, 0.93f * alpha));
    paint_rect(renderer, r, radius, &body);
    // the light caught by its edge
    stroke_rect(renderer, r, radius, fmaxf(1, 0.22f * u),
                rgba(1, 1, 1, 0.30f * alpha), rgba(1, 1, 1, 0.05f * alpha));
}

#define CAP_POINTS 8

// a segment with round ends
static void
draw_line(SDL_Renderer *renderer, float x0, float y0, float x1, float y1,
          float width, SDL_FColor color) {
    float angle = atan2f(y1 - y0, x1 - x0);
    SDL_FPoint points[2 * (CAP_POINTS + 1)];
    for (int i = 0; i <= CAP_POINTS; ++i) {
        float a = angle - PI / 2 + PI * i / CAP_POINTS;
        points[i].x = x1 + width / 2 * cosf(a);
        points[i].y = y1 + width / 2 * sinf(a);
        points[CAP_POINTS + 1 + i].x = x0 - width / 2 * cosf(a);
        points[CAP_POINTS + 1 + i].y = y0 - width / 2 * sinf(a);
    }
    struct paint paint = solid(color);
    fill_polygon(renderer, points, ARRAY_LEN(points), &paint);
}

static void
draw_arc(SDL_Renderer *renderer, float cx, float cy, float radius,
         float from, float to, float width, SDL_FColor color) {
    int steps = 1 + 24 * fabsf(to - from) / (2 * PI);
    for (int i = 0; i < steps; ++i) {
        float a = from + (to - from) * i / steps;
        float b = from + (to - from) * (i + 1) / steps;
        draw_line(renderer, cx + radius * cosf(a), cy + radius * sinf(a),
                  cx + radius * cosf(b), cy + radius * sinf(b), width, color);
    }
}

static const char *
get_glyph(char c) {
    if (c >= 'a' && c <= 'z') {
        c += 'A' - 'a';
    }
    for (unsigned i = 0; i < ARRAY_LEN(GLYPHS); ++i) {
        if (GLYPHS[i].c == c) {
            return GLYPHS[i].strokes;
        }
    }
    return ""; // blank
}

struct font {
    float height;
    float tracking; // between two glyphs, in units (a glyph is 4 by 6 units)
    float weight; // of the strokes, in units
};

// the columns covered by a glyph, so that narrow ones do not take more space
static void
get_glyph_extent(char c, int *min, int *max) {
    const char *s = get_glyph(c);
    if (!*s) {
        *min = 0;
        *max = 2; // a space
        return;
    }
    *min = 4;
    *max = 0;
    while (*s) {
        if (*s == '|' || *s == ' ') {
            ++s;
        } else {
            *min = MIN(*min, s[0] - '0');
            *max = MAX(*max, s[0] - '0');
            s += 2;
        }
    }
}

static float
get_text_width(const struct font *font, const char *text, size_t length) {
    float width = 0;
    for (size_t i = 0; i < length; ++i) {
        int min;
        int max;
        get_glyph_extent(text[i], &min, &max);
        width += max - min + (i ? font->tracking : 0);
    }
    return width * font->height / 6;
}

// draw a text centered vertically on y, starting at x, truncated if wider than
// max_width
static void
draw_text(SDL_Renderer *renderer, const struct font *font, const char *text,
          float x, float y, float max_width, SDL_FColor color) {
    size_t length = strlen(text);
    while (length && get_text_width(font, text, length) > max_width) {
        --length;
    }

    float unit = font->height / 6;
    float top = y - font->height / 2;
    float cursor = x;
    for (size_t i = 0; i < length; ++i) {
        const char *s = get_glyph(text[i]);
        int min;
        int max;
        get_glyph_extent(text[i], &min, &max);
        float left = cursor - min * unit;
        cursor += (max - min + font->tracking) * unit;
        bool connected = false;
        float px = 0;
        float py = 0;
        while (*s) {
            if (*s == '|') {
                connected = false;
                ++s;
            } else if (*s == ' ') {
                ++s;
            } else {
                float nx = left + (s[0] - '0') * unit;
                float ny = top + (s[1] - '0') * unit;
                s += 2;
                if (connected) {
                    draw_line(renderer, px, py, nx, ny, font->weight * unit,
                              color);
                }
                connected = true;
                px = nx;
                py = ny;
            }
        }
    }
}

// The texts written by the user or by the device are painted by the system, to
// support all languages. Painting them is slow, so keep the last ones.
#define TEXT_CACHE_SIZE 96

struct sc_phone3d_text_cache {
    struct {
        char text[256];
        float size;
        float max_width;
        bool bold;
        SDL_Texture *texture; // NULL if it could not be painted
        uint64_t used_at; // 0 if the entry is free
    } entries[TEXT_CACHE_SIZE];
    uint64_t clock;
};

static void
destroy_texts(struct sc_phone3d_text_cache *cache) {
    if (cache) {
        for (int i = 0; i < TEXT_CACHE_SIZE; ++i) {
            SDL_DestroyTexture(cache->entries[i].texture);
        }
        free(cache);
    }
}

// like draw_text(), with the font of the system if possible
// Return the image of a text (owned by the cache), or NULL if there is none
static SDL_Texture *
get_text_texture(struct sc_phone3d_text_cache *cache, SDL_Renderer *renderer,
                 const char *text, float size, float max_width, bool bold) {
    char key[256];
    SDL_utf8strlcpy(key, text, sizeof(key));
    SDL_Texture *texture = NULL;
    if (cache) {
        int found = -1;
        int oldest = 0;
        for (int i = 0; i < TEXT_CACHE_SIZE && found < 0; ++i) {
            if (cache->entries[i].used_at
                    && cache->entries[i].size == size
                    && cache->entries[i].max_width == max_width
                    && cache->entries[i].bold == bold
                    && !strcmp(cache->entries[i].text, key)) {
                found = i;
            } else if (cache->entries[i].used_at
                        < cache->entries[oldest].used_at) {
                oldest = i;
            }
        }
        if (found < 0) {
            found = oldest;
            SDL_DestroyTexture(cache->entries[found].texture);
            memcpy(cache->entries[found].text, key, sizeof(key));
            cache->entries[found].size = size;
            cache->entries[found].max_width = max_width;
            cache->entries[found].bold = bold;
            SDL_Surface *image =
                sc_text_image_create(key, size, max_width, bold);
            cache->entries[found].texture =
                image ? SDL_CreateTextureFromSurface(renderer, image) : NULL;
            SDL_DestroySurface(image);
        }
        cache->entries[found].used_at = ++cache->clock;
        texture = cache->entries[found].texture;
    }
    return texture;
}

static void
draw_any_text(struct sc_phone3d_text_cache *cache, SDL_Renderer *renderer,
              const char *text, float x, float y, float size, float max_width,
              bool bold, SDL_FColor color) {
    SDL_Texture *texture =
        get_text_texture(cache, renderer, text, size, max_width, bold);
    if (!texture) {
        struct font font = {0.72f * size, 1.8f, bold ? 1.0f : 0.8f};
        draw_text(renderer, &font, text, x, y, max_width, color);
        return;
    }

    SDL_FRect dst = {roundf(x), roundf(y - texture->h / 2.f), texture->w,
                     texture->h};
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
    SDL_SetTextureColorModFloat(texture, color.r * color.a, color.g * color.a,
                                color.b * color.a);
    SDL_SetTextureAlphaModFloat(texture, color.a);
    SDL_RenderTexture(renderer, texture, NULL, &dst);
}

static void
draw_centered_text(struct sc_phone3d_text_cache *cache, SDL_Renderer *renderer,
                   const char *text, float x, float y, float size,
                   float max_width, SDL_FColor color) {
    SDL_Texture *texture =
        get_text_texture(cache, renderer, text, size, max_width, true);
    struct font font = {0.72f * size, 1.8f, 1.0f};
    float width = texture ? texture->w
                          : get_text_width(&font, text, strlen(text));
    draw_any_text(cache, renderer, text, x - fminf(width, max_width) / 2, y,
                  size, max_width, true, color);
}

// the icon of a button, in a square of side size centered on (x, y)
static void
draw_icon(SDL_Renderer *renderer, enum button button, bool fullscreen, float x,
          float y, float size, SDL_FColor color) {
    float u = size / 20; // the icons are designed in a 20x20 square
    float w = 1.5f * u;

#define LINE(X0, Y0, X1, Y1) \
    draw_line(renderer, x + (X0) * u, y + (Y0) * u, x + (X1) * u, \
              y + (Y1) * u, w, color)
#define ARC(CX, CY, R, FROM, TO) \
    draw_arc(renderer, x + (CX) * u, y + (CY) * u, (R) * u, FROM, TO, w, color)
#define SQUARE(X, Y, S, R) \
    do { \
        SDL_FRect r = {x + (X) * u, y + (Y) * u, (S) * u, (S) * u}; \
        stroke_rect(renderer, r, (R) * u, w, color, color); \
    } while (0)

    switch (button) {
        case BUTTON_MODELS: {
            SDL_FRect r = {x - 6 * u, y - 10 * u, 12 * u, 20 * u};
            stroke_rect(renderer, r, 3.5f * u, w, color, color);
            LINE(-1.5f, -6.5f, 1.5f, -6.5f);
            break;
        }
        case BUTTON_SKINS:
            // a droplet of paint
            ARC(0, 2.5f, 7, -0.16f * PI, 1.16f * PI);
            LINE(-6.1f, -0.9f, 0, -10);
            LINE(6.1f, -0.9f, 0, -10);
            ARC(0, 2.5f, 3.4f, 0.15f * PI, 0.55f * PI);
            break;
        case BUTTON_FLIP:
            ARC(0, 0, 8, 1.10f * PI, 1.85f * PI);
            ARC(0, 0, 8, 0.10f * PI, 0.85f * PI);
            LINE(7.1f, -3.6f, 7.6f, -8);
            LINE(7.1f, -3.6f, 2.8f, -4.6f);
            LINE(-7.1f, 3.6f, -7.6f, 8);
            LINE(-7.1f, 3.6f, -2.8f, 4.6f);
            break;
        case BUTTON_TILT:
            // a phone in perspective, turning
            LINE(-7, -9, 2, -6);
            LINE(2, -6, 2, 6);
            LINE(2, 6, -7, 9);
            LINE(-7, 9, -7, -9);
            ARC(-1, 0, 9, -0.25f * PI, 0.25f * PI);
            LINE(5.4f, 6.4f, 5.6f, 2.6f);
            LINE(5.4f, 6.4f, 9, 6);
            break;
        case BUTTON_SCREENSHOT: {
            // a camera
            SDL_FRect r = {x - 9 * u, y - 5.5f * u, 18 * u, 13 * u};
            stroke_rect(renderer, r, 3.5f * u, w, color, color);
            LINE(-3.5f, -5, -2, -8);
            LINE(-2, -8, 2, -8);
            LINE(2, -8, 3.5f, -5);
            ARC(0, 1, 3.4f, 0, 2 * PI);
            break;
        }
        case BUTTON_RECORD: {
            ARC(0, 0, 8, 0, 2 * PI);
            SDL_FRect r = {x - 4 * u, y - 4 * u, 8 * u, 8 * u};
            fill_rect(renderer, r, 4 * u, color);
            break;
        }
        case BUTTON_SHOWCASE: {
            // a video
            SDL_FRect r = {x - 9 * u, y - 7 * u, 18 * u, 14 * u};
            stroke_rect(renderer, r, 3.5f * u, w, color, color);
            LINE(-2, -3.2f, 3.4f, 0);
            LINE(3.4f, 0, -2, 3.2f);
            LINE(-2, 3.2f, -2, -3.2f);
            break;
        }
        case BUTTON_ROTATE: {
            // a phone upright, and lying behind
            SDL_FRect r = {x - 9 * u, y - 9 * u, 9 * u, 16 * u};
            stroke_rect(renderer, r, 2.4f * u, w, color, color);
            LINE(3, -1, 7.5f, -1);
            LINE(7.5f, -1, 9, 0.5f);
            LINE(9, 0.5f, 9, 6.5f);
            LINE(9, 6.5f, 7.5f, 8);
            LINE(7.5f, 8, 3, 8);
            ARC(2, -3, 5.5f, -0.45f * PI, -0.05f * PI);
            break;
        }
        case BUTTON_TOOLS:
            for (int i = 0; i < 4; ++i) {
                SQUARE(i & 1 ? 1.4f : -7.4f, i & 2 ? 1.4f : -7.4f, 6, 1.7f);
            }
            break;
        case BUTTON_MOVE:
            // arrows in the four directions
            LINE(-9, 0, 9, 0);
            LINE(0, -9, 0, 9);
            for (int i = -1; i <= 1; i += 2) {
                LINE(i * 9, 0, i * 6.2f, -2.8f);
                LINE(i * 9, 0, i * 6.2f, 2.8f);
                LINE(0, i * 9, -2.8f, i * 6.2f);
                LINE(0, i * 9, 2.8f, i * 6.2f);
            }
            break;
        case BUTTON_FULLSCREEN:
            for (int i = 0; i < 4; ++i) {
                float sx = i & 1 ? 1 : -1;
                float sy = i & 2 ? 1 : -1;
                // the corner is outside, or inside to leave the fullscreen
                float corner = fullscreen ? 2.5f : 7.5f;
                float end = fullscreen ? 7.5f : 2.5f;
                LINE(sx * corner, sy * corner, sx * end, sy * corner);
                LINE(sx * corner, sy * corner, sx * corner, sy * end);
            }
            break;
        case BUTTON_SETTINGS:
            // sliders
            LINE(-8, -6, -1.5f, -6);
            LINE(5, -6, 8, -6);
            ARC(1.7f, -6, 2.4f, 0, 2 * PI);
            LINE(-8, 0, -7, 0);
            LINE(-0.5f, 0, 8, 0);
            ARC(-3.8f, 0, 2.4f, 0, 2 * PI);
            LINE(-8, 6, 0.5f, 6);
            LINE(7, 6, 8, 6);
            ARC(3.7f, 6, 2.4f, 0, 2 * PI);
            break;
        case BUTTON_BACK:
            LINE(3.5f, -8, -4.5f, 0);
            LINE(-4.5f, 0, 3.5f, 8);
            break;
        case BUTTON_HOME:
            ARC(0, 0, 7.5f, 0, 2 * PI);
            break;
        case BUTTON_APP_SWITCH:
            SQUARE(-7, -7, 14, 4);
            break;
        default:
            assert(button == BUTTON_CLOSE);
            LINE(-5, -5, 5, 5);
            LINE(5, -5, -5, 5);
            break;
    }
}

// the icon of a tool, in a square of side size centered on (x, y)
static void
draw_tool_icon(SDL_Renderer *renderer, enum sc_phone3d_icon icon, float x,
               float y, float size, SDL_FColor color) {
    float u = size / 20; // the icons are designed in a 20x20 square
    float w = 1.5f * u;

    switch (icon) {
        case SC_PHONE3D_ICON_FILES:
            // a folder
            LINE(-9, 7, -9, -7);
            LINE(-9, -7, -2.5f, -7);
            LINE(-2.5f, -7, 0, -4);
            LINE(0, -4, 9, -4);
            LINE(9, -4, 9, 7);
            LINE(9, 7, -9, 7);
            break;
        case SC_PHONE3D_ICON_APPS:
            for (int i = 0; i < 9; ++i) {
                float cx = (i % 3 - 1) * 6.5f;
                float cy = (i / 3 - 1) * 6.5f;
                ARC(cx, cy, 1.6f, 0, 2 * PI);
            }
            break;
        case SC_PHONE3D_ICON_WINDOW: {
            // a window, and an arrow leaving it
            LINE(0, -7, -9, -7);
            LINE(-9, -7, -9, 8);
            LINE(-9, 8, 7, 8);
            LINE(7, 8, 7, 1);
            LINE(-1, 1, 9, -9);
            LINE(3.5f, -9, 9, -9);
            LINE(9, -9, 9, -3.5f);
            break;
        }
        case SC_PHONE3D_ICON_DRAW:
            // a pencil
            LINE(-8.5f, 8.5f, -7, 3);
            LINE(-7, 3, 4.5f, -8.5f);
            LINE(4.5f, -8.5f, 8.5f, -4.5f);
            LINE(8.5f, -4.5f, -3, 7);
            LINE(-3, 7, -8.5f, 8.5f);
            LINE(1.5f, -5.5f, 5.5f, -1.5f);
            break;
        case SC_PHONE3D_ICON_TEXT:
            // a letter in the corners of a selection
            for (int i = 0; i < 4; ++i) {
                float sx = i & 1 ? 1 : -1;
                float sy = i & 2 ? 1 : -1;
                LINE(sx * 9, sy * 9, sx * 5, sy * 9);
                LINE(sx * 9, sy * 9, sx * 9, sy * 5);
            }
            LINE(-4, -4.5f, 4, -4.5f);
            LINE(0, -4.5f, 0, 5);
            break;
        case SC_PHONE3D_ICON_REPLAY:
            // a clock going backwards
            ARC(0, 0, 8, -0.85f * PI, 0.8f * PI);
            LINE(-7.1f, -3.6f, -7.6f, -8);
            LINE(-7.1f, -3.6f, -2.8f, -4.6f);
            LINE(0, -4, 0, 0.5f);
            LINE(0, 0.5f, 3, 2.5f);
            break;
        case SC_PHONE3D_ICON_REPORT:
            // a bug
            ARC(0, 1.5f, 5.5f, 0, 2 * PI);
            LINE(0, -4, 0, 7);
            LINE(-2, -4, -4, -8);
            LINE(2, -4, 4, -8);
            for (int side = -1; side <= 1; side += 2) {
                LINE(side * 5, -1, side * 9, -3.5f);
                LINE(side * 5.5f, 2, side * 9.5f, 2);
                LINE(side * 5, 4.5f, side * 9, 7.5f);
            }
            break;
        case SC_PHONE3D_ICON_MACROS:
            // play, in a loop
            ARC(0, 0, 8.5f, -0.35f * PI, 0.85f * PI);
            ARC(0, 0, 8.5f, 1.05f * PI, 1.45f * PI);
            LINE(-2.5f, -4, 4, 0);
            LINE(4, 0, -2.5f, 4);
            LINE(-2.5f, 4, -2.5f, -4);
            break;
        case SC_PHONE3D_ICON_KEYS: {
            // a gamepad
            SDL_FRect r = {x - 10 * u, y - 6 * u, 20 * u, 12 * u};
            stroke_rect(renderer, r, 5.5f * u, w, color, color);
            LINE(-7, 0, -2.5f, 0);
            LINE(-4.7f, -2.3f, -4.7f, 2.3f);
            ARC(3.4f, 1.4f, 0.8f, 0, 2 * PI);
            ARC(6.2f, -1.4f, 0.8f, 0, 2 * PI);
            break;
        }
        case SC_PHONE3D_ICON_NOTIFICATIONS: {
            // a message
            SDL_FRect r = {x - 9 * u, y - 7.5f * u, 18 * u, 12.5f * u};
            stroke_rect(renderer, r, 3 * u, w, color, color);
            LINE(-5, -3.2f, 5, -3.2f);
            LINE(-5, 0.6f, 1.5f, 0.6f);
            LINE(-3, 5, -3, 9);
            LINE(-3, 9, 1.5f, 5);
            break;
        }
        case SC_PHONE3D_ICON_ALERTS:
            // a bell
            ARC(0, -2, 6, PI, 2 * PI);
            LINE(-6, -2, -6, 2.5f);
            LINE(6, -2, 6, 2.5f);
            LINE(-6, 2.5f, -8, 5.5f);
            LINE(6, 2.5f, 8, 5.5f);
            LINE(-8, 5.5f, 8, 5.5f);
            ARC(0, 6.5f, 2.6f, 0.05f * PI, 0.95f * PI);
            break;
        case SC_PHONE3D_ICON_TESTS: {
            // two switches
            SDL_FRect r = {x - 8.5f * u, y - 8.5f * u, 17 * u, 7.4f * u};
            stroke_rect(renderer, r, 3.7f * u, w, color, color);
            ARC(4.8f, -4.8f, 1.3f, 0, 2 * PI);
            r.y = y + 1.1f * u;
            stroke_rect(renderer, r, 3.7f * u, w, color, color);
            ARC(-4.8f, 4.8f, 1.3f, 0, 2 * PI);
            break;
        }
        case SC_PHONE3D_ICON_PHONES: {
            // two phones
            SDL_FRect r = {x - 9.5f * u, y - 8 * u, 8 * u, 16 * u};
            stroke_rect(renderer, r, 2.2f * u, w, color, color);
            r.x = x + 1.5f * u;
            stroke_rect(renderer, r, 2.2f * u, w, color, color);
            break;
        }
        case SC_PHONE3D_ICON_PAIR:
            // a QR code
            SQUARE(-8.5f, -8.5f, 6.5f, 1);
            SQUARE(2, -8.5f, 6.5f, 1);
            SQUARE(-8.5f, 2, 6.5f, 1);
            LINE(2.7f, 2.7f, 5, 2.7f);
            LINE(8, 2.7f, 8, 5);
            LINE(2.7f, 5.5f, 2.7f, 8);
            LINE(5.6f, 8, 8, 8);
            break;
        default: {
            // a landscape
            assert(icon == SC_PHONE3D_ICON_BACKGROUND);
            SDL_FRect r = {x - 9 * u, y - 8 * u, 18 * u, 16 * u};
            stroke_rect(renderer, r, 3 * u, w, color, color);
            ARC(-3.8f, -3, 1.7f, 0, 2 * PI);
            LINE(-8, 5.5f, -3.5f, 1.5f);
            LINE(-3.5f, 1.5f, -0.5f, 4);
            LINE(-0.5f, 4, 4, -1);
            LINE(4, -1, 8, 3);
            break;
        }
    }
#undef LINE
#undef ARC
#undef SQUARE
}

static void
get_hsv(SDL_FColor c, float *h, float *s, float *v) {
    float max = fmaxf(c.r, fmaxf(c.g, c.b));
    float min = fminf(c.r, fminf(c.g, c.b));
    float d = max - min;
    float hue = 0;
    if (d > 0) {
        if (max == c.r) {
            hue = fmodf((c.g - c.b) / d + 6, 6);
        } else if (max == c.g) {
            hue = (c.b - c.r) / d + 2;
        } else {
            hue = (c.r - c.g) / d + 4;
        }
    }
    *h = hue / 6;
    *s = max > 0 ? d / max : 0;
    *v = max;
}

static SDL_FColor
from_hsv(float h, float s, float v) {
    float channels[3];
    for (int i = 0; i < 3; ++i) {
        float k = fmodf(5 - 2 * i + h * 6, 6);
        channels[i] = v - v * s * fmaxf(0, fminf(1, fminf(k, 4 - k)));
    }
    return rgba(channels[0], channels[1], channels[2], 1);
}

void
sc_phone3d_ui_set_theme(struct sc_phone3d_ui *ui, const SDL_Surface *skin,
                        const float frame[3]) {
    SDL_FColor color = rgba(frame[0], frame[1], frame[2], 1);
    if (skin) {
        assert(skin->format == SDL_PIXELFORMAT_RGBA32);
        // the average of the image, the vivid colors weighing the most
        float r = 0;
        float g = 0;
        float b = 0;
        float total = 0;
        int step = 1 + MAX(skin->w, skin->h) / 96;
        for (int y = 0; y < skin->h; y += step) {
            const uint8_t *row =
                (const uint8_t *) skin->pixels + y * skin->pitch;
            for (int x = 0; x < skin->w; x += step) {
                SDL_FColor p = rgba(row[4 * x] / 255.f, row[4 * x + 1] / 255.f,
                                    row[4 * x + 2] / 255.f, 1);
                float h, s, v;
                get_hsv(p, &h, &s, &v);
                float weight = s * s * v * v;
                r += weight * p.r;
                g += weight * p.g;
                b += weight * p.b;
                total += weight;
            }
        }
        if (total > 0) {
            color = rgba(r / total, g / total, b / total, 1);
        }
    }

    float h, s, v;
    get_hsv(color, &h, &s, &v);
    if (s < 0.12f) {
        h = 0.70f; // black, white and gray have no hue of their own
    }
    ui->accent = from_hsv(h, fminf(0.72f, fmaxf(0.55f, s)), 0.96f);
}

// a neighbour of the accent color, for gradients
static SDL_FColor
get_accent_shade(const struct sc_phone3d_ui *ui, float shift, float value) {
    float h, s, v;
    get_hsv(ui->accent, &h, &s, &v);
    return from_hsv(fmodf(h + shift + 1, 1), s, value);
}

static bool
is_button_shown(const struct sc_phone3d_ui *ui, enum button button) {
    bool device = button == BUTTON_BACK || button == BUTTON_HOME
               || button == BUTTON_APP_SWITCH || button == BUTTON_ROTATE
               || button == BUTTON_TOOLS;
    if (button == BUTTON_MOVE && ui->fullscreen) {
        return false; // there is nowhere to move to
    }
    return ui->control || !device;
}

// the size of the window the interface is laid out for: the one of the chosen
// phone, whatever is being tried on
static void
get_frame_size(const struct sc_phone3d_ui *ui, bool landscape, float *w,
               float *h) {
    struct sc_phone3d phone = *ui->phone;
    phone.model = &sc_phone3d_models[ui->settings->model];
    sc_phone3d_get_frame_size(&phone, landscape, w, h);
}

struct dock {
    SDL_FRect buttons[BUTTON_COUNT]; // empty if not shown
    SDL_FRect capsules[GROUP_COUNT];
    SDL_FRect status; // the battery, empty if unknown
    float unit; // pixels per millimeter, smaller if the window is not high
};

// lay the buttons out, return false if the dock is hidden
static bool
get_dock(const struct sc_phone3d_ui *ui, struct dock *dock) {
    memset(dock, 0, sizeof(*dock));
    // always there in fullscreen, to be able to leave it
    if ((!ui->settings->buttons && !ui->fullscreen) || !ui->unit) {
        return false;
    }

    int counts[GROUP_COUNT] = {0};
    for (int i = 0; i < BUTTON_COUNT; ++i) {
        counts[BUTTON_GROUPS[i]] += is_button_shown(ui, i);
    }
    bool status = ui->battery_level >= 0;
    float height = (status ? STATUS_HEIGHT + CAPSULE_GAP : 0) - CAPSULE_GAP;
    for (int g = 0; g < GROUP_COUNT; ++g) {
        if (counts[g]) {
            height += CAPSULE_GAP + 2 * CAPSULE_PADDING
                    + counts[g] * BUTTON_SIZE + (counts[g] - 1) * BUTTON_GAP;
        }
    }

    float frame_w;
    float frame_h;
    get_frame_size(ui, ui->phone->landscape, &frame_w, &frame_h);
    // a phone in landscape is not as high as the dock
    float u = ui->unit * fminf(1, (frame_h - 4) / height);
    dock->unit = u;
    float width = (BUTTON_SIZE + 2 * CAPSULE_PADDING) * u;
    float x = (ui->viewport.width + frame_w * ui->unit) / 2 - width - 2.6f * u;
    if (!ui->settings->buttons) {
        // no room is reserved for it beside the phone
        x = ui->viewport.width - width - 2.6f * u;
    }
    float y = (ui->viewport.height - height * u) / 2;
    if (status) {
        SDL_FRect r = {x, y, width, STATUS_HEIGHT * u};
        dock->status = r;
        y += (STATUS_HEIGHT + CAPSULE_GAP) * u;
    }

    for (int g = 0; g < GROUP_COUNT; ++g) {
        if (!counts[g]) {
            continue;
        }
        SDL_FRect *capsule = &dock->capsules[g];
        capsule->x = x;
        capsule->y = y;
        capsule->w = width;
        float top = y + CAPSULE_PADDING * u;
        for (int i = 0; i < BUTTON_COUNT; ++i) {
            if (BUTTON_GROUPS[i] != g || !is_button_shown(ui, i)) {
                continue;
            }
            SDL_FRect r = {x + CAPSULE_PADDING * u, top, BUTTON_SIZE * u,
                           BUTTON_SIZE * u};
            dock->buttons[i] = r;
            top += (BUTTON_SIZE + BUTTON_GAP) * u;
        }
        capsule->h = top - y + (CAPSULE_PADDING - BUTTON_GAP) * u;
        y += capsule->h + CAPSULE_GAP * u;
    }
    return true;
}

static int
get_card_count(const struct sc_phone3d_ui *ui) {
    if (ui->panel == SC_PHONE3D_PANEL_MODELS) {
        return SC_PHONE3D_MODEL_COUNT;
    }
    if (ui->panel != SC_PHONE3D_PANEL_SKINS) {
        return 0;
    }
    // "Original", the skins, "Add image"
    return ui->settings->skin_count + 2;
}

static bool
is_toggle_shown(const struct sc_phone3d_ui *ui, enum sc_phone3d_toggle toggle) {
    return ui->control || toggle != SC_PHONE3D_TOGGLE_SCREEN_OFF;
}

static int
get_row_count(const struct sc_phone3d_ui *ui) {
    int count = 0;
    for (int i = 0; i < SC_PHONE3D_TOGGLE_COUNT; ++i) {
        count += is_toggle_shown(ui, i);
    }
    return count;
}

static bool
list_has_buttons(const struct sc_phone3d_list *list) {
    return list->buttons[0];
}

static int
get_list_columns(const struct sc_phone3d_ui *ui) {
    return !ui->list.tiles ? 1
         : ui->phone->landscape ? TILE_COLUMNS_LANDSCAPE : TILE_COLUMNS;
}

static float
get_list_row_height(const struct sc_phone3d_list *list) {
    return list->tiles ? TILE_HEIGHT : LIST_ROW_HEIGHT;
}

// the number of rows of some items
static int
get_list_rows(const struct sc_phone3d_ui *ui, int count) {
    int columns = get_list_columns(ui);
    return (count + columns - 1) / columns;
}

// what is above the rows, in the sheet
static float
get_list_header(const struct sc_phone3d_list *list) {
    return ROWS_TOP + (list->searchable ? LIST_SEARCH_HEIGHT + 2 : 0)
         + (list->image ? LIST_IMAGE_SIZE + 2 : 0);
}

// what is below the rows
static float
get_list_footer(const struct sc_phone3d_list *list) {
    return SHEET_PADDING - 1
         + (list->progress >= 0 ? LIST_PROGRESS_HEIGHT : 0)
         + (list_has_buttons(list) ? FOLDER_BUTTON_HEIGHT + 2 : 0);
}

static float
get_list_height(const struct sc_phone3d_ui *ui) {
    const struct sc_phone3d_list *list = &ui->list;
    float frame_w;
    float frame_h;
    get_frame_size(ui, ui->phone->landscape, &frame_w, &frame_h);
    // the height does not depend on the query, not to move while typing
    int rows = MAX(get_list_rows(ui, list->count), 1);
    float height = get_list_header(list) + rows * get_list_row_height(list)
                 + get_list_footer(list);
    return fminf(height, fminf(LIST_HEIGHT, frame_h - 2 * SHEET_BOTTOM));
}

static float
get_sheet_height(const struct sc_phone3d_ui *ui) {
    switch (ui->panel) {
        case SC_PHONE3D_PANEL_MODELS:
            return SHEET_HEIGHT_COLORS;
        case SC_PHONE3D_PANEL_SETTINGS:
            return ROWS_TOP + get_row_count(ui) * ROW_HEIGHT + 2
                 + FOLDER_BUTTON_HEIGHT + SHEET_PADDING;
        case SC_PHONE3D_PANEL_TILT:
            return ROWS_TOP + SLIDER_COUNT * SLIDER_HEIGHT + 2
                 + FOLDER_BUTTON_HEIGHT + SHEET_PADDING;
        case SC_PHONE3D_PANEL_SHOWCASE:
            return ROWS_TOP + OPTION_ROWS * OPTION_ROW_HEIGHT + 1.5f
                 + FOLDER_BUTTON_HEIGHT + SHEET_PADDING;
        case SC_PHONE3D_PANEL_LIST:
            return get_list_height(ui);
        default:
            return SHEET_HEIGHT;
    }
}

static SDL_FRect
get_sheet(const struct sc_phone3d_ui *ui) {
    float u = ui->unit;
    float frame_w;
    float frame_h;
    get_frame_size(ui, ui->phone->landscape, &frame_w, &frame_h);
    float side = ui->settings->buttons ? SC_PHONE3D_UI_WIDTH : 0;

    bool wide = ui->panel == SC_PHONE3D_PANEL_LIST && ui->list.tiles
             && ui->phone->landscape;
    float w = fminf(wide ? TILE_SHEET_WIDTH_LANDSCAPE : SHEET_WIDTH,
                    frame_w - side - 6);
    float center = ui->viewport.width / 2.f - side * u / 2;
    float bottom = ui->viewport.height / 2.f + (frame_h / 2 - SHEET_BOTTOM) * u;

    float h = get_sheet_height(ui);
    SDL_FRect sheet = {
        .x = center - w * u / 2,
        .y = bottom - h * u,
        .w = w * u,
        .h = h * u,
    };
    return sheet;
}

static float
get_max_scroll(const struct sc_phone3d_ui *ui) {
    SDL_FRect sheet = get_sheet(ui);
    if (ui->panel == SC_PHONE3D_PANEL_LIST) {
        const struct sc_phone3d_list *list = &ui->list;
        float room = sheet.h / ui->unit - get_list_header(list)
                   - get_list_footer(list);
        float hidden = get_list_rows(ui, list->shown_count)
                         * get_list_row_height(list) - room;
        return hidden > 0.1f ? hidden : 0; // not a rounding error
    }
    int count = get_card_count(ui);
    float content = count * (CARD_WIDTH + CARD_GAP) - CARD_GAP;
    return fmaxf(0, content + 2 * 4 - sheet.w / ui->unit);
}

static SDL_FRect
get_card(const struct sc_phone3d_ui *ui, const SDL_FRect *sheet, int index) {
    float u = ui->unit;
    int count = get_card_count(ui);
    float content = count * (CARD_WIDTH + CARD_GAP) - CARD_GAP;
    // centered, unless they do not all fit
    float left = get_max_scroll(ui) > 0 ? 4 - ui->scroll
                                        : (sheet->w / u - content) / 2;
    SDL_FRect card = {
        .x = sheet->x + (left + index * (CARD_WIDTH + CARD_GAP)) * u,
        .y = sheet->y + CARDS_TOP * u,
        .w = CARD_WIDTH * u,
        .h = CARD_HEIGHT * u,
    };
    return card;
}

// the colors of the chosen phone
static int
get_swatch_count(const struct sc_phone3d_ui *ui) {
    return ui->panel == SC_PHONE3D_PANEL_MODELS
         ? sc_phone3d_models[ui->settings->model].color_count : 0;
}

static SDL_FRect
get_swatch(const struct sc_phone3d_ui *ui, const SDL_FRect *sheet, int index) {
    float u = ui->unit;
    int count = get_swatch_count(ui);
    float content = count * (SWATCH_SIZE + SWATCH_GAP) - SWATCH_GAP;
    float left = (sheet->w / u - content) / 2;
    SDL_FRect swatch = {
        .x = sheet->x + (left + index * (SWATCH_SIZE + SWATCH_GAP)) * u,
        .y = sheet->y + (SWATCHES_CENTER - SWATCH_SIZE / 2) * u,
        .w = SWATCH_SIZE * u,
        .h = SWATCH_SIZE * u,
    };
    return swatch;
}

// a setting, in the sheet (empty if not shown)
static SDL_FRect
get_row(const struct sc_phone3d_ui *ui, const SDL_FRect *sheet,
        enum sc_phone3d_toggle toggle) {
    SDL_FRect row = {0, 0, 0, 0};
    if (ui->panel != SC_PHONE3D_PANEL_SETTINGS || !is_toggle_shown(ui, toggle)) {
        return row;
    }
    float u = ui->unit;
    int position = 0;
    for (int i = 0; i < (int) toggle; ++i) {
        position += is_toggle_shown(ui, i);
    }
    row.x = sheet->x + (SHEET_PADDING - 2.5f) * u;
    row.y = sheet->y + (ROWS_TOP + position * ROW_HEIGHT) * u;
    row.w = sheet->w - 2 * (SHEET_PADDING - 2.5f) * u;
    row.h = ROW_HEIGHT * u;
    return row;
}

// one of the two buttons below the settings (empty if not shown)
static SDL_FRect
get_folder_button(const struct sc_phone3d_ui *ui, const SDL_FRect *sheet,
                  int id) {
    SDL_FRect r = {0, 0, 0, 0};
    if (ui->panel != SC_PHONE3D_PANEL_SETTINGS) {
        return r;
    }
    float u = ui->unit;
    float gap = 2 * u;
    r.w = (sheet->w - 2 * SHEET_PADDING * u - gap) / 2;
    r.h = FOLDER_BUTTON_HEIGHT * u;
    r.x = sheet->x + SHEET_PADDING * u
        + (id == HIT_CHOOSE_CAPTURES ? r.w + gap : 0);
    r.y = sheet->y + sheet->h - SHEET_PADDING * u - r.h;
    return r;
}

// the track of a slider, in the sheet of the angles
static SDL_FRect
get_slider(const struct sc_phone3d_ui *ui, const SDL_FRect *sheet,
           enum slider slider) {
    float u = ui->unit;
    SDL_FRect r = {
        .x = sheet->x + (SHEET_PADDING + SLIDER_LABEL) * u,
        .y = sheet->y + (ROWS_TOP + slider * SLIDER_HEIGHT) * u,
        .w = sheet->w - 2 * (SHEET_PADDING + SLIDER_LABEL) * u,
        .h = SLIDER_HEIGHT * u,
    };
    return r;
}

static SDL_FRect
get_view_button(const struct sc_phone3d_ui *ui, const SDL_FRect *sheet,
                int index) {
    float u = ui->unit;
    int count = ARRAY_LEN(VIEWS);
    float gap = 1.6f * u;
    float w = (sheet->w - 2 * SHEET_PADDING * u - (count - 1) * gap) / count;
    SDL_FRect r = {
        .x = sheet->x + SHEET_PADDING * u + index * (w + gap),
        .y = sheet->y + sheet->h - (SHEET_PADDING + FOLDER_BUTTON_HEIGHT) * u,
        .w = w,
        .h = FOLDER_BUTTON_HEIGHT * u,
    };
    return r;
}

// a choice of the showcase, on the right of the preview
static SDL_FRect
get_option(const struct sc_phone3d_ui *ui, const SDL_FRect *sheet, int row,
           int column, int columns) {
    float u = ui->unit;
    float left = SHEET_PADDING + PREVIEW_WIDTH + 3;
    float width = sheet->w / u - left - SHEET_PADDING;
    float w = (width - (columns - 1) * OPTION_GAP) / columns;
    SDL_FRect r = {
        .x = sheet->x + (left + column * (w + OPTION_GAP)) * u,
        .y = sheet->y + (ROWS_TOP + row * OPTION_ROW_HEIGHT) * u,
        .w = w * u,
        .h = OPTION_HEIGHT * u,
    };
    return r;
}

static SDL_FRect
get_background(const struct sc_phone3d_ui *ui, const SDL_FRect *sheet,
               int index) {
    // a disc, in the last row
    SDL_FRect r = get_option(ui, sheet, OPTION_ROWS - 1, index,
                             SC_SHOWCASE_BACKGROUND_COUNT);
    float d = fminf(fminf(r.w, r.h), 4.8f * ui->unit);
    SDL_FRect disc = {r.x + (r.w - d) / 2, r.y + (r.h - d) / 2, d, d};
    return disc;
}

static SDL_FRect
get_record_showcase(const struct sc_phone3d_ui *ui, const SDL_FRect *sheet) {
    float u = ui->unit;
    SDL_FRect r = {
        .x = sheet->x + SHEET_PADDING * u,
        .y = sheet->y + sheet->h - (SHEET_PADDING + FOLDER_BUTTON_HEIGHT) * u,
        .w = sheet->w - 2 * SHEET_PADDING * u,
        .h = FOLDER_BUTTON_HEIGHT * u,
    };
    return r;
}

static SDL_FRect
get_preview(const struct sc_phone3d_ui *ui, const SDL_FRect *sheet) {
    float u = ui->unit;
    struct sc_size size = sc_showcase_get_size(ui->settings->showcase.shape);
    float w = PREVIEW_WIDTH * u;
    float h = (OPTION_ROWS * OPTION_ROW_HEIGHT
                - (OPTION_ROW_HEIGHT - OPTION_HEIGHT)) * u;
    float scale = fminf(w / size.width, h / size.height);
    SDL_FRect r = {
        .w = size.width * scale,
        .h = size.height * scale,
    };
    r.x = sheet->x + SHEET_PADDING * u + (w - r.w) / 2;
    r.y = sheet->y + ROWS_TOP * u + (h - r.h) / 2;
    return r;
}

struct sc_size
sc_phone3d_ui_get_preview_size(const struct sc_phone3d_ui *ui) {
    struct sc_size size = {0, 0};
    if (ui->panel == SC_PHONE3D_PANEL_SHOWCASE && ui->unit) {
        SDL_FRect sheet = get_sheet(ui);
        SDL_FRect r = get_preview(ui, &sheet);
        size.width = MAX(1, r.w);
        size.height = MAX(1, r.h);
    }
    return size;
}

// the part of the sheet where the rows are visible
static SDL_FRect
get_list_area(const struct sc_phone3d_ui *ui, const SDL_FRect *sheet) {
    float u = ui->unit;
    float top = get_list_header(&ui->list) * u;
    SDL_FRect r = {
        .x = sheet->x + (SHEET_PADDING - 2.5f) * u,
        .y = sheet->y + top,
        .w = sheet->w - 2 * (SHEET_PADDING - 2.5f) * u,
        .h = sheet->h - top - get_list_footer(&ui->list) * u,
    };
    return r;
}

// a row (or a tile), given its position among those shown
static SDL_FRect
get_list_row(const struct sc_phone3d_ui *ui, const SDL_FRect *sheet, int index) {
    SDL_FRect r = get_list_area(ui, sheet);
    int columns = get_list_columns(ui);
    float height = get_list_row_height(&ui->list);
    r.w /= columns;
    r.x += index % columns * r.w;
    r.y += (index / columns * height - ui->scroll) * ui->unit;
    r.h = height * ui->unit;
    return r;
}

static const struct font LIST_BUTTON_FONT = {1.55f, 1.8f, 0.95f};

// the button of a row (empty if none)
static SDL_FRect
get_list_row_button(const struct sc_phone3d_ui *ui, const SDL_FRect *row,
                    const struct sc_phone3d_list_item *item) {
    SDL_FRect r = {0, 0, 0, 0};
    if (item->button) {
        float u = ui->unit;
        r.w = (get_text_width(&LIST_BUTTON_FONT, item->button,
                              strlen(item->button)) + 5) * u;
        r.h = 5.6f * u;
        r.x = row->x + row->w - r.w - 1.6f * u;
        r.y = row->y + (row->h - r.h) / 2;
    }
    return r;
}

static SDL_FRect
get_list_button(const struct sc_phone3d_ui *ui, const SDL_FRect *sheet,
                int index) {
    SDL_FRect r = {0, 0, 0, 0};
    const struct sc_phone3d_list *list = &ui->list;
    if (!list->buttons[index]) {
        return r;
    }
    int count = 0;
    while (count < SC_PHONE3D_LIST_BUTTONS && list->buttons[count]) {
        ++count;
    }
    float u = ui->unit;
    float gap = 1.6f * u;
    r.w = (sheet->w - 2 * SHEET_PADDING * u - (count - 1) * gap) / count;
    r.h = FOLDER_BUTTON_HEIGHT * u;
    r.x = sheet->x + SHEET_PADDING * u + index * (r.w + gap);
    r.y = sheet->y + sheet->h - (SHEET_PADDING - 1) * u - r.h;
    return r;
}

// the bar showing what is in progress (empty if nothing is)
static SDL_FRect
get_list_progress(const struct sc_phone3d_ui *ui, const SDL_FRect *sheet) {
    SDL_FRect r = {0, 0, 0, 0};
    if (ui->list.progress >= 0) {
        float u = ui->unit;
        r.x = sheet->x + SHEET_PADDING * u;
        r.w = sheet->w - 2 * SHEET_PADDING * u;
        r.y = sheet->y + sheet->h - get_list_footer(&ui->list) * u;
        r.h = LIST_PROGRESS_HEIGHT * u;
    }
    return r;
}

static SDL_FRect
get_list_cancel(const struct sc_phone3d_ui *ui, const SDL_FRect *sheet) {
    SDL_FRect r = get_list_progress(ui, sheet);
    float d = 5 * ui->unit;
    SDL_FRect button = {r.x + r.w - d, r.y + (r.h - d) / 2, r.w ? d : 0, d};
    return button;
}

static SDL_FRect
get_list_back(const struct sc_phone3d_ui *ui, const SDL_FRect *sheet) {
    float u = ui->unit;
    SDL_FRect r = {sheet->x + 3.5f * u, sheet->y + 3.5f * u,
                   ui->list.has_back ? 6 * u : 0, 6 * u};
    return r;
}

static const struct font TOAST_FONT = {2.0f, 2.2f, 0.9f}; // in millimeters

// the message at the top of the phone (empty if there is none)
static SDL_FRect
get_toast(const struct sc_phone3d_ui *ui) {
    SDL_FRect r = {0, 0, 0, 0};
    if (!ui->toast_at) {
        return r;
    }
    float u = ui->unit;
    float frame_w;
    float frame_h;
    get_frame_size(ui, ui->phone->landscape, &frame_w, &frame_h);
    float side = ui->settings->buttons ? SC_PHONE3D_UI_WIDTH : 0;
    r.w = (get_text_width(&TOAST_FONT, ui->toast, strlen(ui->toast)) + 9) * u;
    r.h = 7.6f * u;
    r.x = ui->viewport.width / 2.f - side * u / 2 - r.w / 2;
    r.y = (ui->viewport.height - frame_h * u) / 2 + 20 * u;
    return r;
}

static SDL_FRect
get_close_button(const struct sc_phone3d_ui *ui, const SDL_FRect *sheet) {
    float u = ui->unit;
    SDL_FRect r = {sheet->x + sheet->w - 9.5f * u, sheet->y + 3.5f * u,
                   6 * u, 6 * u};
    return r;
}

static inline bool
contains(const SDL_FRect *r, float x, float y) {
    return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h;
}

static int
hit_list(const struct sc_phone3d_ui *ui, const SDL_FRect *sheet, float x,
         float y) {
    const struct sc_phone3d_list *list = &ui->list;
    SDL_FRect r = get_list_back(ui, sheet);
    if (contains(&r, x, y)) {
        return HIT_LIST_BACK;
    }
    r = get_list_cancel(ui, sheet);
    if (contains(&r, x, y)) {
        return HIT_LIST_CANCEL;
    }
    for (int i = 0; i < SC_PHONE3D_LIST_BUTTONS; ++i) {
        r = get_list_button(ui, sheet, i);
        if (contains(&r, x, y)) {
            return HIT_LIST_BUTTON + i;
        }
    }
    r = get_list_area(ui, sheet);
    if (contains(&r, x, y)) {
        int columns = get_list_columns(ui);
        int row = ((y - r.y) / ui->unit + ui->scroll)
                / get_list_row_height(list);
        int column = MIN((x - r.x) * columns / r.w, columns - 1);
        row = row * columns + column; // the position of the item
        if (row < list->shown_count) {
            int index = list->shown[row];
            SDL_FRect rect = get_list_row(ui, sheet, row);
            SDL_FRect button =
                get_list_row_button(ui, &rect, &list->items[index]);
            return HIT_LIST_ITEM + 2 * index + contains(&button, x, y);
        }
    }
    return HIT_SHEET;
}

// (empty if there is none)
static SDL_FRect
get_bar(const struct sc_phone3d_ui *ui) {
    SDL_FRect r = {0, 0, 0, 0};
    if (!ui->bar.shown || ui->panel != SC_PHONE3D_PANEL_NONE || !ui->unit) {
        return r;
    }
    float u = ui->unit;
    float frame_w;
    float frame_h;
    get_frame_size(ui, ui->phone->landscape, &frame_w, &frame_h);
    float side = ui->settings->buttons ? SC_PHONE3D_UI_WIDTH : 0;
    int rows = ui->bar.second_row ? 2 : 1;
    r.w = fminf(SHEET_WIDTH, frame_w - side - 6) * u;
    r.h = (rows * BAR_ROW_HEIGHT + (rows + 1) * BAR_PADDING) * u;
    r.x = ui->viewport.width / 2.f - side * u / 2 - r.w / 2;
    float middle = ui->viewport.height / 2.f;
    float edge = (frame_h / 2 - SHEET_BOTTOM) * u;
    r.y = ui->bar.top ? middle - edge : middle + edge - r.h;
    return r;
}

static const struct font BAR_FONT = {1.75f, 2.0f, 0.95f};

// the buttons fill the row, unless there is a title
static SDL_FRect
get_bar_button(const struct sc_phone3d_ui *ui, const SDL_FRect *bar,
               int index) {
    const struct sc_phone3d_bar *b = &ui->bar;
    float u = ui->unit;
    bool second = b->second_row && index >= b->second_row;
    int first = second ? b->second_row : 0;
    int end = second || !b->second_row ? SC_PHONE3D_BAR_BUTTONS
                                       : b->second_row;
    float widths = 0; // of the texts
    float before = 0;
    int count = 0;
    for (int i = first; i < end && b->buttons[i]; ++i) {
        float width = get_text_width(&BAR_FONT, b->buttons[i],
                                     strlen(b->buttons[i])) * u;
        before = i < index ? before + width : before;
        widths += width;
        ++count;
    }
    float gap = 1.2f * u;
    float right = bar->x + bar->w - 1.8f * u;
    float left = bar->x + 1.8f * u;
    if (second && b->color >= 0) {
        left += SC_ANNOTATION_COLORS * 6.2f * u + gap;
    }
    float padding = (right - left - widths - (count - 1) * gap) / count;
    if (!second && b->title[0]) {
        padding = 5.6f * u;
        left = right - widths - count * padding - (count - 1) * gap;
    }
    SDL_FRect r = {
        .x = left + before + (index - first) * (padding + gap),
        .y = bar->y + (BAR_PADDING + (second ? BAR_ROW_HEIGHT + BAR_PADDING
                                             : 0)) * u,
        .w = get_text_width(&BAR_FONT, b->buttons[index],
                            strlen(b->buttons[index])) * u + padding,
        .h = BAR_ROW_HEIGHT * u,
    };
    return r;
}

static SDL_FRect
get_bar_color(const struct sc_phone3d_ui *ui, const SDL_FRect *bar,
              int index) {
    float u = ui->unit;
    float d = 5.2f * u;
    float row = bar->y + bar->h - (BAR_PADDING + BAR_ROW_HEIGHT / 2) * u;
    SDL_FRect r = {bar->x + (2.4f + index * 6.2f) * u, row - d / 2, d, d};
    return r;
}

static int
hit_bar(const struct sc_phone3d_ui *ui, float x, float y) {
    SDL_FRect bar = get_bar(ui);
    if (!contains(&bar, x, y)) {
        return HIT_NONE;
    }
    for (int i = 0; i < SC_PHONE3D_BAR_BUTTONS && ui->bar.buttons[i]; ++i) {
        SDL_FRect r = get_bar_button(ui, &bar, i);
        if (contains(&r, x, y)) {
            return HIT_BAR_BUTTON + i;
        }
    }
    for (int i = 0; i < SC_ANNOTATION_COLORS && ui->bar.color >= 0; ++i) {
        SDL_FRect r = get_bar_color(ui, &bar, i);
        if (contains(&r, x, y)) {
            return HIT_BAR_COLOR + i;
        }
    }
    return HIT_BAR;
}

static int
hit(const struct sc_phone3d_ui *ui, float x, float y) {
    if (!ui->unit) {
        return HIT_NONE;
    }

    SDL_FRect toast = get_toast(ui);
    if (contains(&toast, x, y)) {
        return HIT_TOAST;
    }

    struct dock dock;
    if (get_dock(ui, &dock)) {
        for (int i = 0; i < BUTTON_COUNT; ++i) {
            if (contains(&dock.buttons[i], x, y)) {
                return HIT_BUTTON + i;
            }
        }
        for (int g = 0; g < GROUP_COUNT; ++g) {
            if (contains(&dock.capsules[g], x, y)) {
                return HIT_DOCK;
            }
        }
        if (contains(&dock.status, x, y)) {
            return HIT_DOCK;
        }
    }

    if (ui->panel == SC_PHONE3D_PANEL_NONE) {
        return hit_bar(ui, x, y);
    }

    SDL_FRect sheet = get_sheet(ui);
    if (!contains(&sheet, x, y)) {
        return HIT_NONE;
    }

    SDL_FRect close = get_close_button(ui, &sheet);
    if (contains(&close, x, y)) {
        return HIT_CLOSE_SHEET;
    }

    if (ui->panel == SC_PHONE3D_PANEL_LIST) {
        return hit_list(ui, &sheet, x, y);
    }

    for (int i = 0; i < get_swatch_count(ui); ++i) {
        SDL_FRect swatch = get_swatch(ui, &sheet, i);
        if (contains(&swatch, x, y)) {
            return HIT_SWATCH + i;
        }
    }

    for (int i = 0; i < SC_PHONE3D_TOGGLE_COUNT; ++i) {
        SDL_FRect row = get_row(ui, &sheet, i);
        if (contains(&row, x, y)) {
            return HIT_ROW + i;
        }
    }

    if (ui->panel == SC_PHONE3D_PANEL_TILT) {
        for (int i = 0; i < SLIDER_COUNT; ++i) {
            SDL_FRect r = get_slider(ui, &sheet, i);
            if (contains(&r, x, y)) {
                return HIT_SLIDER + i;
            }
        }
        for (int i = 0; i < (int) ARRAY_LEN(VIEWS); ++i) {
            SDL_FRect r = get_view_button(ui, &sheet, i);
            if (contains(&r, x, y)) {
                return HIT_VIEW + i;
            }
        }
    }

    if (ui->panel == SC_PHONE3D_PANEL_SHOWCASE) {
        for (int i = 0; i < (int) ARRAY_LEN(OPTIONS); ++i) {
            SDL_FRect r = get_option(ui, &sheet, OPTIONS[i].row,
                                     OPTIONS[i].column, OPTIONS[i].columns);
            if (contains(&r, x, y)) {
                return HIT_OPTION + i;
            }
        }
        for (int i = 0; i < SC_SHOWCASE_BACKGROUND_COUNT; ++i) {
            SDL_FRect r = get_background(ui, &sheet, i);
            if (contains(&r, x, y)) {
                return HIT_BACKGROUND + i;
            }
        }
        SDL_FRect r = get_record_showcase(ui, &sheet);
        if (contains(&r, x, y)) {
            return HIT_RECORD_SHOWCASE;
        }
    }

    for (int i = HIT_OPEN_CAPTURES; i <= HIT_CHOOSE_CAPTURES; ++i) {
        SDL_FRect r = get_folder_button(ui, &sheet, i);
        if (contains(&r, x, y)) {
            return i;
        }
    }

    for (int i = 0; i < get_card_count(ui); ++i) {
        SDL_FRect card = get_card(ui, &sheet, i);
        if (contains(&card, x, y)) {
            return HIT_CARD + i;
        }
    }
    return HIT_SHEET;
}

// a picture of the back of a phone
static SDL_Texture *
create_model_thumbnail(SDL_Renderer *renderer,
                       const struct sc_phone3d_model *model, int color, int w,
                       int h) {
    SDL_Texture *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                                             SDL_TEXTUREACCESS_TARGET, w, h);
    if (!texture
            || !SDL_SetTextureBlendMode(texture,
                                        SDL_BLENDMODE_BLEND_PREMULTIPLIED)
            || !SDL_SetRenderTarget(renderer, texture)) {
        LOGW("Could not paint a thumbnail: %s", SDL_GetError());
        SDL_DestroyTexture(texture);
        return NULL;
    }

    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
    SDL_RenderClear(renderer);

    struct sc_phone3d phone;
    sc_phone3d_init(&phone);
    sc_phone3d_set_model(&phone, model);
    sc_phone3d_set_color(&phone, color);
    struct sc_size viewport = {w, h};
    struct sc_size content = {1080, 2400};
    sc_phone3d_layout(&phone, viewport, content);
    phone.yaw = PI - 0.22f;
    sc_phone3d_render(&phone, renderer, NULL, NULL, SC_ORIENTATION_0);
    sc_phone3d_destroy(&phone);

    return texture;
}

// a reduced copy of a skin image
static SDL_Texture *
create_skin_thumbnail(SDL_Renderer *renderer,
                      const struct sc_phone3d_settings *settings, int index,
                      int height) {
    SDL_Surface *image = sc_phone3d_settings_load_skin(settings, index);
    if (!image) {
        return NULL;
    }

    int width = MAX(1, (int64_t) image->w * height / image->h);
    SDL_Surface *small =
        SDL_ScaleSurface(image, width, height, SDL_SCALEMODE_LINEAR);
    SDL_DestroySurface(image);
    if (!small) {
        LOGW("Could not scale a skin: %s", SDL_GetError());
        return NULL;
    }

    SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer, small);
    SDL_DestroySurface(small);
    return texture;
}

static void
destroy_thumbnails(struct sc_phone3d_ui *ui) {
    for (int i = 0; i < SC_PHONE3D_MODEL_COUNT; ++i) {
        SDL_DestroyTexture(ui->model_thumbnails[i]);
        ui->model_thumbnails[i] = NULL;
    }
    sc_phone3d_ui_reset_skins(ui);
}

void
sc_phone3d_ui_init(struct sc_phone3d_ui *ui,
                   const struct sc_phone3d_settings *settings,
                   struct sc_phone3d *phone, bool control) {
    memset(ui, 0, sizeof(*ui));
    ui->settings = settings;
    ui->phone = phone;
    ui->control = control;
    ui->panel = SC_PHONE3D_PANEL_NONE;
    ui->hover = HIT_NONE;
    ui->pressed = HIT_NONE;
    ui->battery_level = -1;
    ui->preview_model = SC_PHONE3D_NO_PREVIEW;
    ui->preview_skin = SC_PHONE3D_NO_PREVIEW;
    ui->preview_color = SC_PHONE3D_NO_PREVIEW;
    const struct sc_phone3d_model *model = &sc_phone3d_models[settings->model];
    int color = settings->colors[settings->model];
    for (int i = 0; i < SC_PHONE3D_TOGGLE_COUNT; ++i) {
        ui->switches[i] = settings->toggles[i];
    }
    sc_phone3d_ui_set_theme(ui, NULL, model->colors[color].frame);
    sc_phone3d_list_init(&ui->list);
    ui->texts = calloc(1, sizeof(*ui->texts));
    if (!ui->texts) {
        LOG_OOM(); // the fallback font will be used
    }
}

void
sc_phone3d_ui_destroy(struct sc_phone3d_ui *ui) {
    destroy_texts(ui->texts);
    SDL_DestroyTexture(ui->list_image);
    sc_phone3d_list_destroy(&ui->list);
    destroy_thumbnails(ui);
}

void
sc_phone3d_ui_reset_skins(struct sc_phone3d_ui *ui) {
    for (int i = 0; i < ui->skin_thumbnail_count; ++i) {
        SDL_DestroyTexture(ui->skin_thumbnails[i]);
    }
    free(ui->skin_thumbnails);
    ui->skin_thumbnails = NULL;
    ui->skin_thumbnail_count = 0;
}

void
sc_phone3d_ui_prepare(struct sc_phone3d_ui *ui, SDL_Renderer *renderer,
                      struct sc_size viewport, bool landscape) {
    float frame_w;
    float frame_h;
    get_frame_size(ui, landscape, &frame_w, &frame_h);
    ui->viewport = viewport;
    ui->unit = fminf(viewport.width / frame_w, viewport.height / frame_h);

    float w = CARD_WIDTH * ui->unit;
    float h = CARD_HEIGHT * ui->unit;
    // the window has been resized (small changes are not worth repainting)
    if (fabsf(w - ui->thumbnail_w) > 0.15f * ui->thumbnail_w) {
        destroy_thumbnails(ui);
        ui->thumbnail_w = w;
    }

    if (ui->list_image_version != ui->list.image_version) {
        SDL_DestroyTexture(ui->list_image);
        ui->list_image = ui->list.image
                ? SDL_CreateTextureFromSurface(renderer, ui->list.image) : NULL;
        ui->list_image_version = ui->list.image_version;
    }

    if (ui->panel == SC_PHONE3D_PANEL_NONE) {
        return;
    }

    SDL_Texture *target = SDL_GetRenderTarget(renderer);
    // the chosen phone also illustrates the "Original" skin
    for (int i = 0; i < SC_PHONE3D_MODEL_COUNT; ++i) {
        bool needed = ui->panel == SC_PHONE3D_PANEL_MODELS
                   || i == ui->settings->model;
        int color = ui->settings->colors[i];
        if (ui->thumbnail_colors[i] != color) {
            SDL_DestroyTexture(ui->model_thumbnails[i]);
            ui->model_thumbnails[i] = NULL;
        }
        if (needed && !ui->model_thumbnails[i]) {
            ui->model_thumbnails[i] =
                create_model_thumbnail(renderer, &sc_phone3d_models[i], color,
                                       w, h);
            ui->thumbnail_colors[i] = color;
        }
    }
    SDL_SetRenderTarget(renderer, target);

    int count = ui->settings->skin_count;
    if (ui->panel == SC_PHONE3D_PANEL_SKINS
            && ui->skin_thumbnail_count != count) {
        sc_phone3d_ui_reset_skins(ui);
        ui->skin_thumbnails = calloc(count, sizeof(*ui->skin_thumbnails));
        if (!ui->skin_thumbnails) {
            LOG_OOM();
            return;
        }
        ui->skin_thumbnail_count = count;
        for (int i = 0; i < count; ++i) {
            ui->skin_thumbnails[i] =
                create_skin_thumbnail(renderer, ui->settings, i, h);
        }
    }
}

// the name of a card, without extension for a skin
static void
get_card_name(const struct sc_phone3d_ui *ui, int index, char *name,
              size_t size) {
    const struct sc_phone3d_settings *settings = ui->settings;
    if (ui->panel == SC_PHONE3D_PANEL_MODELS) {
        SDL_strlcpy(name, sc_phone3d_models[index].name, size);
    } else if (index == 0) {
        SDL_strlcpy(name, "Original", size);
    } else if (index == settings->skin_count + 1) {
        SDL_strlcpy(name, "Add image", size);
    } else {
        const char *file = settings->skins[index - 1];
        const char *dot = strrchr(file, '.');
        size_t length = dot ? (size_t) (dot - file) : strlen(file);
        length = MIN(length, size - 1);
        memcpy(name, file, length);
        name[length] = '\0';
    }
}

static int
get_selected_card(const struct sc_phone3d_ui *ui) {
    return ui->panel == SC_PHONE3D_PANEL_MODELS ? ui->settings->model
                                                : ui->settings->skin + 1;
}

static void
render_card(const struct sc_phone3d_ui *ui, SDL_Renderer *renderer, int index,
            SDL_FRect r, float alpha) {
    float u = ui->unit;
    bool models = ui->panel == SC_PHONE3D_PANEL_MODELS;
    bool add = !models && index == ui->settings->skin_count + 1;
    bool selected = !add && index == get_selected_card(ui);
    bool hovered = ui->hover == HIT_CARD + index;

    if (hovered) {
        // lifted
        r.x -= 0.6f * u;
        r.y -= 2.0f * u;
        r.w += 1.2f * u;
        r.h += 1.9f * u;
    }

    float radius = 3.6f * u;
    draw_shadow(renderer, r, radius, (hovered ? 2.4f : 0.8f) * u,
                (hovered ? 5 : 3) * u, (hovered ? 0.55f : 0.35f) * alpha);

    if (selected) {
        SDL_FRect halo = {r.x - 0.9f * u, r.y - 0.9f * u, r.w + 1.8f * u,
                          r.h + 1.8f * u};
        struct paint ring =
            gradient(fade(get_accent_shade(ui, -0.05f, 1), alpha),
                     fade(get_accent_shade(ui, 0.12f, 1), alpha));
        paint_rect(renderer, halo, radius + 0.9f * u, &ring);
    }

    struct paint back = gradient(rgba(0.27f, 0.27f, 0.33f, alpha),
                                 rgba(0.14f, 0.14f, 0.18f, alpha));
    if (add) {
        back = gradient(rgba(1, 1, 1, (hovered ? 0.14f : 0.07f) * alpha),
                        rgba(1, 1, 1, 0.03f * alpha));
    }
    paint_rect(renderer, r, radius, &back);

    float cx = r.x + r.w / 2;
    float cy = r.y + r.h / 2;
    SDL_Texture *texture = NULL;
    if (models) {
        texture = ui->model_thumbnails[index];
    } else if (index == 0) {
        texture = ui->model_thumbnails[ui->settings->model];
    } else if (!add && index - 1 < ui->skin_thumbnail_count) {
        texture = ui->skin_thumbnails[index - 1];
    }

    if (texture) {
        if (models || index == 0) {
            SDL_SetTextureAlphaModFloat(texture, alpha);
            // the alpha is premultiplied
            SDL_SetTextureColorModFloat(texture, alpha, alpha, alpha);
            SDL_RenderTexture(renderer, texture, NULL, &r);
        } else {
            // the part of the image covering the card
            float scale = fmaxf(r.w / texture->w, r.h / texture->h);
            struct paint image = solid(rgba(1, 1, 1, alpha));
            image.texture = texture;
            image.map = r;
            image.uv.w = r.w / scale / texture->w;
            image.uv.h = r.h / scale / texture->h;
            image.uv.x = (1 - image.uv.w) / 2;
            image.uv.y = (1 - image.uv.h) / 2;
            paint_rect(renderer, r, radius, &image);
        }
    }

    if (add) {
        SDL_FColor color = rgba(1, 1, 1, 0.85f * alpha);
        draw_arc(renderer, cx, cy, 4.2f * u, 0, 2 * PI, 0.35f * u,
                 fade(color, 0.45f));
        draw_line(renderer, cx - 2 * u, cy, cx + 2 * u, cy, 0.6f * u, color);
        draw_line(renderer, cx, cy - 2 * u, cx, cy + 2 * u, 0.6f * u, color);
    }

    stroke_rect(renderer, r, radius, fmaxf(1, 0.2f * u),
                rgba(1, 1, 1, 0.28f * alpha), rgba(1, 1, 1, 0.04f * alpha));

    if (selected) {
        // a check mark
        float x = r.x + r.w - 2.6f * u;
        float y = r.y + r.h - 2.6f * u;
        SDL_FRect badge = {x - 2.1f * u, y - 2.1f * u, 4.2f * u, 4.2f * u};
        draw_shadow(renderer, badge, 2.1f * u, 0.4f * u, 1.5f * u,
                    0.4f * alpha);
        fill_rect(renderer, badge, 2.1f * u, rgba(1, 1, 1, alpha));
        SDL_FColor ink = fade(get_accent_shade(ui, 0, 0.62f), alpha);
        draw_line(renderer, x - 1.0f * u, y, x - 0.2f * u, y + 0.8f * u,
                  0.55f * u, ink);
        draw_line(renderer, x - 0.2f * u, y + 0.8f * u, x + 1.1f * u,
                  y - 0.8f * u, 0.55f * u, ink);
    }
}

// the colors the maker sells the chosen phone in
static void
render_swatches(const struct sc_phone3d_ui *ui, SDL_Renderer *renderer,
                const SDL_FRect *sheet, float alpha) {
    float u = ui->unit;
    const struct sc_phone3d_model *model =
        &sc_phone3d_models[ui->settings->model];
    int selected = ui->settings->colors[ui->settings->model];
    int named = selected;

    for (int i = 0; i < get_swatch_count(ui); ++i) {
        const struct sc_phone3d_color *color = &model->colors[i];
        SDL_FRect r = get_swatch(ui, sheet, i);
        if (ui->hover == HIT_SWATCH + i) {
            named = i;
            r.x -= 0.5f * u;
            r.y -= 0.5f * u;
            r.w += u;
            r.h += u;
        }

        draw_shadow(renderer, r, r.w / 2, 0.6f * u, 2.5f * u, 0.45f * alpha);
        if (i == selected) {
            float ring = 1.1f * u;
            SDL_FRect outer = {r.x - ring, r.y - ring, r.w + 2 * ring,
                               r.h + 2 * ring};
            stroke_rect(renderer, outer, outer.w / 2, 0.55f * u,
                        fade(get_accent_shade(ui, -0.05f, 1), alpha),
                        fade(get_accent_shade(ui, 0.12f, 1), alpha));
        }

        const float *top = color->back[0];
        const float *bottom = color->back[3];
        struct paint paint = gradient(
            rgba(top[0] / 255, top[1] / 255, top[2] / 255, alpha),
            rgba(bottom[0] / 255, bottom[1] / 255, bottom[2] / 255, alpha));
        paint_rect(renderer, r, r.w / 2, &paint);
        stroke_rect(renderer, r, r.w / 2, fmaxf(1, 0.2f * u),
                    rgba(1, 1, 1, 0.45f * alpha),
                    rgba(1, 1, 1, 0.10f * alpha));
    }

    char caption[64];
    SDL_snprintf(caption, sizeof(caption), "%s%s", model->colors[named].name,
                 ui->settings->skin >= 0 ? " - skin covers back" : "");
    struct font font = {1.8f * u, 2.0f, 0.9f};
    float max_width = sheet->w - 6 * u;
    float width = get_text_width(&font, caption, strlen(caption));
    float x = sheet->x + (sheet->w - fminf(width, max_width)) / 2;
    draw_text(renderer, &font, caption, x, sheet->y + CAPTION_CENTER * u,
              max_width, rgba(1, 1, 1, 0.72f * alpha));
}

// a text button of a sheet
static void
render_text_button(const struct sc_phone3d_ui *ui, SDL_Renderer *renderer,
                   SDL_FRect r, const char *label, bool hovered, float alpha) {
    struct font font = {1.9f * ui->unit, 2.0f, 0.9f};
    fill_rect(renderer, r, r.h / 2,
              rgba(1, 1, 1, (hovered ? 0.22f : 0.10f) * alpha));
    float width = get_text_width(&font, label, strlen(label));
    draw_text(renderer, &font, label, r.x + (r.w - width) / 2, r.y + r.h / 2,
              r.w, rgba(1, 1, 1, 0.92f * alpha));
}

// the angles of the phone, then some views to choose
static void
render_tilt(const struct sc_phone3d_ui *ui, SDL_Renderer *renderer,
            const SDL_FRect *sheet, float alpha) {
    float u = ui->unit;
    struct font font = {2.1f * u, 2.0f, 0.85f};
    SDL_FColor text = rgba(1, 1, 1, 0.92f * alpha);

    for (int i = 0; i < SLIDER_COUNT; ++i) {
        SDL_FRect r = get_slider(ui, sheet, i);
        float cy = r.y + r.h / 2;
        float angle = i == SLIDER_YAW ? ui->phone->yaw : ui->phone->pitch;
        float at = r.x + r.w * clamp01((angle / SLIDERS[i].max + 1) / 2);
        float middle = r.x + r.w / 2;

        SDL_FRect track = {r.x, cy - 0.6f * u, r.w, 1.2f * u};
        fill_rect(renderer, track, track.h / 2, rgba(1, 1, 1, 0.16f * alpha));
        // from the center, where the phone is straight
        SDL_FRect part = {fminf(at, middle), track.y, fabsf(at - middle),
                          track.h};
        if (part.w > 1) {
            fill_rect(renderer, part, part.h / 2, fade(ui->accent, alpha));
        }

        bool held = ui->hover == HIT_SLIDER + i
                 || ui->pressed == HIT_SLIDER + i;
        float d = (held ? 4.6f : 3.8f) * u;
        SDL_FRect knob = {at - d / 2, cy - d / 2, d, d};
        draw_shadow(renderer, knob, d / 2, 0.3f * u, 1.4f * u, 0.45f * alpha);
        fill_rect(renderer, knob, d / 2, rgba(1, 1, 1, alpha));

        float left = sheet->x + SHEET_PADDING * u;
        draw_text(renderer, &font, SLIDERS[i].name, left, cy,
                  SLIDER_LABEL * u, text);
        char value[16];
        SDL_snprintf(value, sizeof(value), "%d",
                     (int) lroundf(angle * 180 / PI));
        float width = get_text_width(&font, value, strlen(value));
        draw_text(renderer, &font, value,
                  sheet->x + sheet->w - SHEET_PADDING * u - width, cy, width,
                  text);
    }

    for (int i = 0; i < (int) ARRAY_LEN(VIEWS); ++i) {
        render_text_button(ui, renderer, get_view_button(ui, sheet, i),
                           VIEWS[i].name, ui->hover == HIT_VIEW + i, alpha);
    }
}

// the settings, each with a switch, then the buttons of the captures folder
static void
render_settings(const struct sc_phone3d_ui *ui, SDL_Renderer *renderer,
                const SDL_FRect *sheet, float alpha) {
    float u = ui->unit;
    struct font font = {2.1f * u, 2.0f, 0.85f};
    SDL_FColor on_top = fade(get_accent_shade(ui, -0.05f, 1), alpha);
    SDL_FColor on_bottom = fade(get_accent_shade(ui, 0.12f, 0.85f), alpha);

    for (int i = 0; i < SC_PHONE3D_TOGGLE_COUNT; ++i) {
        SDL_FRect row = get_row(ui, sheet, i);
        if (!row.w) {
            continue;
        }
        if (ui->hover == HIT_ROW + i) {
            fill_rect(renderer, row, 2.4f * u, rgba(1, 1, 1, 0.08f * alpha));
        }

        float t = ease_in_out(ui->switches[i]);
        float cy = row.y + row.h / 2;
        SDL_FRect track = {row.x + row.w - 11 * u, cy - 2.2f * u, 8.4f * u,
                           4.4f * u};
        SDL_FColor off = rgba(1, 1, 1, 0.16f * alpha);
        struct paint paint = gradient(blend(off, on_top, t),
                                      blend(off, on_bottom, t));
        paint_rect(renderer, track, track.h / 2, &paint);
        float d = track.h - 1.0f * u;
        SDL_FRect knob = {track.x + 0.5f * u + t * (track.w - track.h),
                          track.y + 0.5f * u, d, d};
        draw_shadow(renderer, knob, d / 2, 0.2f * u, u, 0.4f * alpha);
        fill_rect(renderer, knob, d / 2, rgba(1, 1, 1, alpha));

        draw_text(renderer, &font, sc_phone3d_toggle_names[i], row.x + 2.5f * u,
                  cy, track.x - row.x - 4 * u, rgba(1, 1, 1, 0.92f * alpha));
    }

    static const char *const labels[] = {"Open folder", "Change folder"};
    for (int i = 0; i < 2; ++i) {
        int id = HIT_OPEN_CAPTURES + i;
        render_text_button(ui, renderer, get_folder_button(ui, sheet, id),
                           labels[i], ui->hover == id, alpha);
    }
}

static bool
is_option_selected(const struct sc_phone3d_ui *ui, int index) {
    const struct sc_showcase_config *config = &ui->settings->showcase;
    int value = OPTIONS[index].value;
    switch (OPTIONS[index].action) {
        case SC_PHONE3D_ACTION_SHOWCASE_SHAPE:
            return (int) config->shape == value;
        case SC_PHONE3D_ACTION_SHOWCASE_MOTION:
            return (int) config->motion == value;
        default:
            return config->taps == value;
    }
}

static const char *
get_option_label(int index) {
    int value = OPTIONS[index].value;
    switch (OPTIONS[index].action) {
        case SC_PHONE3D_ACTION_SHOWCASE_SHAPE:
            return sc_showcase_shape_names[value];
        case SC_PHONE3D_ACTION_SHOWCASE_MOTION:
            return sc_showcase_motion_names[value];
        default:
            return value ? "Taps" : "No taps";
    }
}

// the preview and the choices of the showcase
static void
render_showcase(const struct sc_phone3d_ui *ui, SDL_Renderer *renderer,
                const SDL_FRect *sheet, float alpha) {
    float u = ui->unit;

    if (ui->showcase_preview) {
        SDL_FRect r = get_preview(ui, sheet);
        draw_shadow(renderer, r, 1.8f * u, 0.6f * u, 3 * u, 0.45f * alpha);
        struct paint image = solid(rgba(1, 1, 1, alpha));
        image.texture = ui->showcase_preview;
        image.map = r;
        image.uv = (SDL_FRect) {0, 0, 1, 1};
        paint_rect(renderer, r, 1.8f * u, &image);
        stroke_rect(renderer, r, 1.8f * u, fmaxf(1, 0.2f * u),
                    rgba(1, 1, 1, 0.28f * alpha),
                    rgba(1, 1, 1, 0.10f * alpha));
    }

    struct font font = {1.55f * u, 1.8f, 0.95f};
    for (int i = 0; i < (int) ARRAY_LEN(OPTIONS); ++i) {
        SDL_FRect r = get_option(ui, sheet, OPTIONS[i].row, OPTIONS[i].column,
                                 OPTIONS[i].columns);
        bool hovered = ui->hover == HIT_OPTION + i;
        if (is_option_selected(ui, i)) {
            struct paint fill = gradient(
                fade(get_accent_shade(ui, -0.05f, 1), alpha),
                fade(get_accent_shade(ui, 0.12f, 0.85f), alpha));
            paint_rect(renderer, r, r.h / 2, &fill);
        } else {
            fill_rect(renderer, r, r.h / 2,
                      rgba(1, 1, 1, (hovered ? 0.22f : 0.10f) * alpha));
        }
        const char *label = get_option_label(i);
        float width = get_text_width(&font, label, strlen(label));
        draw_text(renderer, &font, label, r.x + (r.w - width) / 2,
                  r.y + r.h / 2, r.w, rgba(1, 1, 1, 0.95f * alpha));
    }

    for (int i = 0; i < SC_SHOWCASE_BACKGROUND_COUNT; ++i) {
        const struct sc_showcase_background *background =
            &sc_showcase_backgrounds[i];
        SDL_FRect r = get_background(ui, sheet, i);
        if (i == ui->settings->showcase.background) {
            float ring = 0.9f * u;
            SDL_FRect outer = {r.x - ring, r.y - ring, r.w + 2 * ring,
                               r.h + 2 * ring};
            stroke_rect(renderer, outer, outer.w / 2, 0.5f * u,
                        fade(get_accent_shade(ui, -0.05f, 1), alpha),
                        fade(get_accent_shade(ui, 0.12f, 1), alpha));
        }
        const float *top = background->top;
        const float *bottom = background->bottom;
        struct paint paint = gradient(rgba(top[0], top[1], top[2], alpha),
                                      rgba(bottom[0], bottom[1], bottom[2],
                                           alpha));
        paint_rect(renderer, r, r.w / 2, &paint);
        if (i == SC_SHOWCASE_BACKGROUND_IMAGE) {
            SDL_SetRenderDrawColorFloat(renderer, 1, 1, 1, alpha);
            SDL_RenderLine(renderer, r.x + r.w * 0.3f, r.y + r.h * 0.5f,
                           r.x + r.w * 0.7f, r.y + r.h * 0.5f);
            SDL_RenderLine(renderer, r.x + r.w * 0.5f, r.y + r.h * 0.3f,
                           r.x + r.w * 0.5f, r.y + r.h * 0.7f);
        }
        bool hovered = ui->hover == HIT_BACKGROUND + i;
        stroke_rect(renderer, r, r.w / 2, fmaxf(1, 0.2f * u),
                    rgba(1, 1, 1, (hovered ? 0.95f : 0.45f) * alpha),
                    rgba(1, 1, 1, (hovered ? 0.95f : 0.15f) * alpha));
    }

    SDL_FRect r = get_record_showcase(ui, sheet);
    bool hovered = ui->hover == HIT_RECORD_SHOWCASE;
    fill_rect(renderer, r, r.h / 2,
              rgba(0.95f, 0.27f, 0.33f, (hovered ? 1 : 0.85f) * alpha));
    render_text_button(ui, renderer, r,
                       ui->recording_since ? "Stop recording"
                                           : "Record showcase", false, alpha);
}

static void
render_tiles(const struct sc_phone3d_ui *ui, SDL_Renderer *renderer,
             const SDL_FRect *sheet, float alpha) {
    const struct sc_phone3d_list *list = &ui->list;
    float u = ui->unit;
    uint64_t age = SDL_GetTicks() - ui->opened_at;
    SDL_FRect area = get_list_area(ui, sheet);
    for (int i = 0; i < list->shown_count; ++i) {
        SDL_FRect tile = get_list_row(ui, sheet, i);
        if (tile.y >= area.y + area.h || tile.y + tile.h <= area.y) {
            continue;
        }
        // one after the other
        float t = ease_out(((float) age - 40 - i * TILE_DELAY)
                           / OPEN_DURATION);
        float a = t * alpha;
        if (a <= 0.01f) {
            continue;
        }
        tile.y += (1 - t) * 5 * u;

        int index = list->shown[i];
        const struct sc_phone3d_list_item *item = &list->items[index];
        int id = HIT_LIST_ITEM + 2 * index;
        bool hovered = ui->hover == id;
        bool pressed = hovered && ui->pressed == id;

        float margin = (pressed ? 1.3f : 0.7f) * u;
        SDL_FRect r = {tile.x + margin, tile.y + margin,
                       tile.w - 2 * margin, tile.h - 2 * margin};
        if (item->marked) {
            struct paint paint =
                gradient(fade(get_accent_shade(ui, 0, 0.95f), a),
                         fade(get_accent_shade(ui, 0.1f, 0.8f), a));
            paint_rect(renderer, r, 3 * u, &paint);
        }
        float light = pressed ? 0.26f : hovered ? 0.18f : 0.07f;
        fill_rect(renderer, r, 3 * u, rgba(1, 1, 1, light * a));
        if (hovered) {
            SDL_FColor border = fade(ui->accent, 0.9f * a);
            stroke_rect(renderer, r, 3 * u, 0.3f * u, border, border);
        }

        SDL_FColor white = rgba(1, 1, 1, 0.95f * a);
        float cx = r.x + r.w / 2;
        float cy = r.y + r.h / 2;
        draw_tool_icon(renderer, item->icon, cx, cy - 2.4f * u,
                       (hovered && !pressed ? 6.2f : 5.6f) * u, white);
        draw_centered_text(ui->texts, renderer, item->label, cx,
                           cy + 4.2f * u, 2.5f * u, r.w - 2 * u, white);
    }
}

static void
render_list(const struct sc_phone3d_ui *ui, SDL_Renderer *renderer,
            const SDL_FRect *sheet, float alpha) {
    const struct sc_phone3d_list *list = &ui->list;
    float u = ui->unit;
    SDL_FColor white = rgba(1, 1, 1, 0.95f * alpha);
    SDL_FColor gray = rgba(1, 1, 1, 0.55f * alpha);
    SDL_FRect area = get_list_area(ui, sheet);
    float left = sheet->x + SHEET_PADDING * u;

    SDL_FRect back = get_list_back(ui, sheet);
    if (back.w) {
        fill_rect(renderer, back, back.w / 2,
                  rgba(1, 1, 1, (ui->hover == HIT_LIST_BACK ? 0.22f : 0.08f)
                                    * alpha));
        draw_icon(renderer, BUTTON_BACK, false, back.x + back.w / 2,
                  back.y + back.h / 2, 0.62f * back.w, white);
    }

    if (list->searchable) {
        SDL_FRect r = {left, sheet->y + ROWS_TOP * u,
                       sheet->w - 2 * SHEET_PADDING * u,
                       LIST_SEARCH_HEIGHT * u};
        fill_rect(renderer, r, r.h / 2, rgba(1, 1, 1, 0.10f * alpha));
        float cy = r.y + r.h / 2;
        draw_arc(renderer, r.x + 4 * u, cy - 0.3f * u, 1.2f * u, 0, 2 * PI,
                 0.35f * u, gray);
        draw_line(renderer, r.x + 4.9f * u, cy + 0.6f * u, r.x + 5.8f * u,
                  cy + 1.5f * u, 0.35f * u, gray);
        draw_any_text(ui->texts, renderer,
                      list->query[0] ? list->query : "Type to search",
                      r.x + 7.6f * u, cy, 3.1f * u, r.w - 10 * u, false,
                      list->query[0] ? white : gray);
    }

    if (list->image && ui->list_image) {
        float size = LIST_IMAGE_SIZE * u;
        SDL_FRect r = {sheet->x + (sheet->w - size) / 2,
                       area.y - size - 2 * u, size, size};
        fill_rect(renderer, r, 3 * u, rgba(1, 1, 1, alpha));
        SDL_FRect inner = {r.x + 2 * u, r.y + 2 * u, r.w - 4 * u, r.h - 4 * u};
        SDL_SetTextureScaleMode(ui->list_image, SDL_SCALEMODE_NEAREST);
        SDL_SetTextureAlphaModFloat(ui->list_image, alpha);
        SDL_RenderTexture(renderer, ui->list_image, NULL, &inner);
    }

    if (!list->shown_count) {
        const char *message = list->count ? "Nothing found" : list->message;
        draw_any_text(ui->texts, renderer, message, left,
                      area.y + LIST_ROW_HEIGHT * u / 2, 3.1f * u,
                      sheet->w - 2 * SHEET_PADDING * u, false, gray);
    }

    SDL_Rect clip = {area.x, area.y, area.w, area.h};
    SDL_SetRenderClipRect(renderer, &clip);
    if (list->tiles) {
        render_tiles(ui, renderer, sheet, alpha);
    }
    int first = ui->scroll / LIST_ROW_HEIGHT;
    for (int i = MAX(0, first); i < list->shown_count && !list->tiles; ++i) {
        SDL_FRect row = get_list_row(ui, sheet, i);
        if (row.y >= area.y + area.h) {
            break;
        }
        int index = list->shown[i];
        const struct sc_phone3d_list_item *item = &list->items[index];
        int id = HIT_LIST_ITEM + 2 * index;
        if (item->marked) {
            fill_rect(renderer, row, 2.4f * u,
                      fade(get_accent_shade(ui, 0, 0.9f), 0.45f * alpha));
        }
        if (ui->hover == id || ui->hover == id + 1) {
            fill_rect(renderer, row, 2.4f * u, rgba(1, 1, 1, 0.08f * alpha));
        }

        SDL_FRect button = get_list_row_button(ui, &row, item);
        float x = row.x + 2.5f * u;
        float width = (button.w ? button.x : row.x + row.w) - x - 2 * u;
        float cy = row.y + row.h / 2;
        bool detailed = item->detail && *item->detail;
        draw_any_text(ui->texts, renderer, item->label, x,
                      cy - (detailed ? 1.7f * u : 0), 3.2f * u, width, true,
                      white);
        if (detailed) {
            draw_any_text(ui->texts, renderer, item->detail, x, cy + 2.1f * u,
                          2.5f * u, width, false, gray);
        }
        if (button.w) {
            fill_rect(renderer, button, button.h / 2,
                      rgba(1, 1, 1, (ui->hover == id + 1 ? 0.30f : 0.13f)
                                        * alpha));
            struct font font = {LIST_BUTTON_FONT.height * u,
                                LIST_BUTTON_FONT.tracking,
                                LIST_BUTTON_FONT.weight};
            draw_text(renderer, &font, item->button, button.x + 2.5f * u, cy,
                      button.w, white);
        }
    }
    SDL_SetRenderClipRect(renderer, NULL);

    float max_scroll = get_max_scroll(ui);
    if (max_scroll > 0) {
        SDL_FRect track = {sheet->x + sheet->w - 2 * u, area.y, 0.8f * u,
                           area.h};
        SDL_FRect thumb = track;
        float room = area.h / u;
        thumb.h = fmaxf(6 * u, track.h * room / (max_scroll + room));
        thumb.y += (track.h - thumb.h) * clamp01(ui->scroll / max_scroll);
        fill_rect(renderer, track, track.w / 2, rgba(1, 1, 1, 0.10f * alpha));
        fill_rect(renderer, thumb, thumb.w / 2, fade(ui->accent, alpha));
    }

    SDL_FRect progress = get_list_progress(ui, sheet);
    if (progress.w) {
        SDL_FRect cancel = get_list_cancel(ui, sheet);
        float width = cancel.x - progress.x - 2 * u;
        draw_any_text(ui->texts, renderer, list->progress_text, progress.x,
                      progress.y + 2.6f * u, 2.5f * u, width, false, white);
        SDL_FRect track = {progress.x, progress.y + 5.6f * u, width, 1.0f * u};
        fill_rect(renderer, track, track.h / 2, rgba(1, 1, 1, 0.16f * alpha));
        track.w = fmaxf(track.h, track.w * clamp01(list->progress));
        fill_rect(renderer, track, track.h / 2, fade(ui->accent, alpha));
        fill_rect(renderer, cancel, cancel.h / 2,
                  rgba(1, 1, 1, (ui->hover == HIT_LIST_CANCEL ? 0.30f : 0.13f)
                                    * alpha));
        draw_icon(renderer, BUTTON_CLOSE, false, cancel.x + cancel.w / 2,
                  cancel.y + cancel.h / 2, 0.6f * cancel.w, white);
    }

    for (int i = 0; i < SC_PHONE3D_LIST_BUTTONS && list->buttons[i]; ++i) {
        render_text_button(ui, renderer, get_list_button(ui, sheet, i),
                           list->buttons[i], ui->hover == HIT_LIST_BUTTON + i,
                           alpha);
    }
}

static void
render_sheet(const struct sc_phone3d_ui *ui, SDL_Renderer *renderer) {
    float u = ui->unit;
    uint64_t age = SDL_GetTicks() - ui->opened_at;
    float open = ease_out((float) age / OPEN_DURATION);

    SDL_FRect sheet = get_sheet(ui);
    sheet.y += (1 - open) * 9 * u;
    draw_glass(renderer, sheet, 7 * u, u, open);

    // the category, then the name of what is tried on or chosen
    bool settings = ui->panel == SC_PHONE3D_PANEL_SETTINGS;
    bool tilt = ui->panel == SC_PHONE3D_PANEL_TILT;
    bool showcase = ui->panel == SC_PHONE3D_PANEL_SHOWCASE;
    bool list = ui->panel == SC_PHONE3D_PANEL_LIST;
    // the tile under the pointer is explained in the title
    const struct sc_phone3d_list_item *tile = NULL;
    if (list && ui->list.tiles && ui->hover >= HIT_LIST_ITEM) {
        int index = (ui->hover - HIT_LIST_ITEM) / 2;
        tile = index < ui->list.count ? &ui->list.items[index] : NULL;
    }
    const char *category =
        tile ? tile->label
             : list ? ui->list.category
             : settings ? "Capture and window"
                 : showcase ? "Video of the phone"
                 : tilt ? "Angle of the phone"
                 : ui->panel == SC_PHONE3D_PANEL_MODELS ? "Phone and color"
                                                        : "Choose skin";
    struct font small = {1.7f * u, 2.6f, 1.0f};
    struct font big = {3.1f * u, 2.0f, 0.75f};
    float indent = list && ui->list.has_back ? 6 : 0; // beside the button
    float left = sheet.x + (5.5f + indent) * u;
    float max_width = sheet.w - (17 + indent) * u;
    draw_text(renderer, &small, category, left, sheet.y + 5 * u, max_width,
              fade(blend(ui->accent, rgba(1, 1, 1, 1), 0.25f), open));

    int count = get_card_count(ui);
    int named = ui->hover >= HIT_CARD ? ui->hover - HIT_CARD
                                      : get_selected_card(ui);
    if (list) {
        bool detailed = tile && tile->detail;
        draw_any_text(ui->texts, renderer,
                      detailed ? tile->detail : ui->list.title, left,
                      sheet.y + 9.6f * u, (detailed ? 3.2f : 4.2f) * u,
                      max_width, true,
                      rgba(1, 1, 1, 0.97f * open));
    } else if (named >= 0 && named < count) {
        char name[64];
        get_card_name(ui, named, name, sizeof(name));
        draw_text(renderer, &big, name, left, sheet.y + 10 * u, max_width,
                  rgba(1, 1, 1, 0.97f * open));
    } else if (settings || tilt || showcase) {
        const char *title = settings ? "Settings"
                                     : tilt ? "Tilt" : "Showcase";
        if (ui->hover >= HIT_BACKGROUND && ui->hover < HIT_RECORD_SHOWCASE) {
            int background = ui->hover - HIT_BACKGROUND;
            title = sc_showcase_backgrounds[background].name;
        }
        draw_text(renderer, &big, title, left, sheet.y + 10 * u, max_width,
                  rgba(1, 1, 1, 0.97f * open));
    }

    SDL_FRect close = get_close_button(ui, &sheet);
    bool hovered = ui->hover == HIT_CLOSE_SHEET;
    fill_rect(renderer, close, close.w / 2,
              rgba(1, 1, 1, (hovered ? 0.22f : 0.08f) * open));
    draw_icon(renderer, BUTTON_CLOSE, false, close.x + close.w / 2,
              close.y + close.h / 2, 0.62f * close.w, rgba(1, 1, 1, open));

    SDL_Rect clip = {sheet.x + u, sheet.y, sheet.w - 2 * u, sheet.h};
    SDL_SetRenderClipRect(renderer, &clip);
    for (int i = 0; i < count; ++i) {
        SDL_FRect card = get_card(ui, &sheet, i);
        // one after the other
        float t = ease_out(((float) age - 60 - i * CARD_DELAY)
                           / OPEN_DURATION);
        // and faded out beyond the edges
        float inside = fminf(card.x + card.w - sheet.x,
                             sheet.x + sheet.w - card.x) / card.w;
        float alpha = t * clamp01(inside);
        if (alpha > 0.01f) {
            card.y += (1 - t) * 6 * u;
            render_card(ui, renderer, i, card, alpha);
        }
    }
    SDL_SetRenderClipRect(renderer, NULL);

    if (ui->panel == SC_PHONE3D_PANEL_MODELS) {
        render_swatches(ui, renderer, &sheet, open);
    } else if (settings) {
        render_settings(ui, renderer, &sheet, open);
    } else if (tilt) {
        render_tilt(ui, renderer, &sheet, open);
    } else if (showcase) {
        render_showcase(ui, renderer, &sheet, open);
    } else if (list) {
        render_list(ui, renderer, &sheet, open);
        return;
    }

    float max_scroll = get_max_scroll(ui);
    if (max_scroll > 0) {
        SDL_FRect track = {sheet.x + sheet.w / 2 - 9 * u,
                           sheet.y + sheet.h - 3.6f * u, 18 * u, 0.8f * u};
        fill_rect(renderer, track, track.h / 2, rgba(1, 1, 1, 0.14f * open));
        float total = max_scroll + sheet.w / u;
        SDL_FRect thumb = track;
        thumb.w = track.w * (sheet.w / u) / total;
        thumb.x += (track.w - thumb.w) * ui->scroll / max_scroll;
        fill_rect(renderer, thumb, thumb.h / 2, fade(ui->accent, open));
    }
}

// a label pointing at a button of the dock
static void
render_tip(SDL_Renderer *renderer, const struct dock *dock, int button,
           const char *label, float glow) {
    float u = dock->unit;
    SDL_FRect r = dock->buttons[button];
    struct font font = {2.0f * u, 2.2f, 0.9f};
    float width = get_text_width(&font, label, strlen(label)) + 7 * u;
    float right = dock->capsules[BUTTON_GROUPS[button]].x - 2.4f * u
                + (1 - glow) * 2 * u;
    float cy = r.y + r.h / 2;
    SDL_FRect pill = {right - width, cy - 3.3f * u, width, 6.6f * u};
    draw_glass(renderer, pill, pill.h / 2, u, glow);
    struct paint arrow = solid(rgba(0.11f, 0.11f, 0.14f, 0.92f * glow));
    SDL_FPoint points[] = {
        {right - 0.3f * u, cy - 1.3f * u},
        {right + 1.4f * u, cy},
        {right - 0.3f * u, cy + 1.3f * u},
    };
    fill_polygon(renderer, points, 3, &arrow);
    draw_text(renderer, &font, label, pill.x + 3.5f * u, cy, width,
              rgba(1, 1, 1, glow));
}

static void
render_toast(const struct sc_phone3d_ui *ui, SDL_Renderer *renderer) {
    SDL_FRect r = get_toast(ui);
    if (!r.w) {
        return;
    }
    float u = ui->unit;
    float age = SDL_GetTicks() - ui->toast_at;
    float alpha = ease_out(fminf(age, TOAST_DURATION - age) / TOAST_FADE);
    r.y -= (1 - alpha) * 3 * u;
    draw_glass(renderer, r, r.h / 2, u, alpha);
    if (ui->hover == HIT_TOAST) {
        fill_rect(renderer, r, r.h / 2, rgba(1, 1, 1, 0.12f * alpha));
    }
    struct font font = {TOAST_FONT.height * u, TOAST_FONT.tracking,
                        TOAST_FONT.weight};
    draw_text(renderer, &font, ui->toast, r.x + 4.5f * u, r.y + r.h / 2, r.w,
              rgba(1, 1, 1, alpha));
}

static void
render_bar(const struct sc_phone3d_ui *ui, SDL_Renderer *renderer) {
    SDL_FRect bar = get_bar(ui);
    if (!bar.w) {
        return;
    }
    const struct sc_phone3d_bar *b = &ui->bar;
    float u = ui->unit;
    draw_glass(renderer, bar, (BAR_ROW_HEIGHT / 2 + BAR_PADDING) * u, u, 1);
    if (b->title[0] && b->buttons[0]) {
        SDL_FRect first = get_bar_button(ui, &bar, 0);
        float x = bar.x + 4.5f * u;
        draw_any_text(ui->texts, renderer, b->title, x,
                      first.y + first.h / 2, 2.9f * u, first.x - x - u, true,
                      rgba(1, 1, 1, 0.95f));
    }
    for (int i = 0; i < SC_PHONE3D_BAR_BUTTONS && b->buttons[i]; ++i) {
        SDL_FRect r = get_bar_button(ui, &bar, i);
        bool hovered = ui->hover == HIT_BAR_BUTTON + i;
        if (b->selected >> i & 1) {
            struct paint fill = gradient(get_accent_shade(ui, -0.05f, 1),
                                         get_accent_shade(ui, 0.12f, 0.85f));
            paint_rect(renderer, r, r.h / 2, &fill);
        } else {
            fill_rect(renderer, r, r.h / 2,
                      rgba(1, 1, 1, hovered ? 0.24f : 0.10f));
        }
        struct font font = {BAR_FONT.height * u, BAR_FONT.tracking,
                            BAR_FONT.weight};
        float width = get_text_width(&font, b->buttons[i],
                                     strlen(b->buttons[i]));
        draw_text(renderer, &font, b->buttons[i], r.x + (r.w - width) / 2,
                  r.y + r.h / 2, r.w, rgba(1, 1, 1, 0.95f));
    }
    for (int i = 0; i < SC_ANNOTATION_COLORS && b->color >= 0; ++i) {
        SDL_FRect r = get_bar_color(ui, &bar, i);
        const float *c = sc_annotation_colors[i];
        bool chosen = i == b->color;
        float inset = (chosen ? 1.1f : ui->hover == HIT_BAR_COLOR + i ? 0.2f
                                                                      : 0.6f)
                    * u;
        SDL_FRect dot = {r.x + inset, r.y + inset, r.w - 2 * inset,
                         r.h - 2 * inset};
        fill_rect(renderer, dot, dot.w / 2, rgba(c[0], c[1], c[2], 1));
        if (chosen) {
            stroke_rect(renderer, r, r.w / 2, 0.4f * u, rgba(1, 1, 1, 1),
                        rgba(1, 1, 1, 1));
        }
    }
}

// the keys touching the screen, where they touch it
static void
render_keys(const struct sc_phone3d_ui *ui, SDL_Renderer *renderer) {
    if (!ui->keys || cosf(ui->phone->yaw) <= 0.1f) {
        return;
    }
    float u = ui->unit;
    for (int i = 0; i < ui->keys->count; ++i) {
        const struct sc_game_key *key = &ui->keys->keys[i];
        // from the frame to the content
        float x = key->x;
        float y = key->y;
        switch (ui->orientation) {
            case SC_ORIENTATION_0: break;
            case SC_ORIENTATION_90: x = 1 - key->y; y = key->x; break;
            case SC_ORIENTATION_180: x = 1 - key->x; y = 1 - key->y; break;
            case SC_ORIENTATION_270: x = key->y; y = 1 - key->x; break;
            case SC_ORIENTATION_FLIP_0: x = 1 - key->x; break;
            case SC_ORIENTATION_FLIP_90: x = 1 - key->y; y = 1 - key->x; break;
            case SC_ORIENTATION_FLIP_180: y = 1 - key->y; break;
            default: x = key->y; y = key->x; break;
        }
        sc_phone3d_project(ui->phone, x, y, &x, &y);

        const char *name = sc_game_keys_get_name(key);
        struct font font = {1.9f * u, 2.0f, 0.95f};
        float width = get_text_width(&font, name, strlen(name));
        float h = 6.6f * u;
        float w = fmaxf(h, width + 3.4f * u);
        SDL_FRect r = {x - w / 2, y - h / 2, w, h};
        fill_rect(renderer, r, h / 2,
                  key->down ? fade(get_accent_shade(ui, 0, 1), 0.85f)
                            : rgba(0.05f, 0.05f, 0.08f, 0.55f));
        stroke_rect(renderer, r, h / 2, 0.25f * u, rgba(1, 1, 1, 0.7f),
                    rgba(1, 1, 1, 0.4f));
        draw_text(renderer, &font, name, x - width / 2, y, w,
                  rgba(1, 1, 1, 0.95f));
    }
}

// the battery and the connection
static void
render_status(const struct sc_phone3d_ui *ui, SDL_Renderer *renderer,
              const struct dock *dock) {
    SDL_FRect r = dock->status;
    if (!r.w) {
        return;
    }
    float u = dock->unit;
    draw_glass(renderer, r, 3.6f * u, u, 1);

    float cx = r.x + r.w / 2;
    SDL_FRect battery = {cx - 3.9f * u, r.y + 1.7f * u, 7.4f * u, 3.7f * u};
    SDL_FRect tip = {battery.x + battery.w + 0.2f * u,
                     battery.y + battery.h / 2 - 0.7f * u, 0.6f * u, 1.4f * u};
    SDL_FColor color = ui->battery_charging ? rgba(0.20f, 0.78f, 0.40f, 1)
                     : ui->battery_level <= 20 ? rgba(0.95f, 0.27f, 0.33f, 1)
                     : rgba(1, 1, 1, 0.42f);
    fill_rect(renderer, battery, 1.1f * u, rgba(1, 1, 1, 0.16f));
    fill_rect(renderer, tip, 0.3f * u, rgba(1, 1, 1, 0.42f));
    SDL_FRect level = battery;
    level.w = fmaxf(2.2f * u, battery.w * ui->battery_level / 100);
    fill_rect(renderer, level, 1.1f * u, color);

    char text[8];
    SDL_snprintf(text, sizeof(text), "%d", ui->battery_level);
    struct font font = {1.7f * u, 1.8f, 1.1f};
    float width = get_text_width(&font, text, strlen(text));
    draw_text(renderer, &font, text, battery.x + (battery.w - width) / 2,
              battery.y + battery.h / 2, r.w, rgba(1, 1, 1, 1));

    if (ui->connection) {
        struct font small = {1.15f * u, 1.9f, 0.9f};
        width = get_text_width(&small, ui->connection, strlen(ui->connection));
        draw_text(renderer, &small, ui->connection, cx - width / 2,
                  r.y + 7.4f * u, r.w, rgba(1, 1, 1, 0.75f));
    }
}

static void
render_dock(const struct sc_phone3d_ui *ui, SDL_Renderer *renderer) {
    struct dock dock;
    if (!get_dock(ui, &dock)) {
        return;
    }

    float u = dock.unit;
    for (int g = 0; g < GROUP_COUNT; ++g) {
        if (dock.capsules[g].h) {
            draw_glass(renderer, dock.capsules[g], dock.capsules[g].w / 2, u,
                       1);
        }
    }

    render_status(ui, renderer, &dock);

    int tip = -1;
    for (int i = 0; i < BUTTON_COUNT; ++i) {
        SDL_FRect r = dock.buttons[i];
        if (!r.w) {
            continue;
        }

        float glow = ease_out(ui->glow[i]);
        bool active =
            (i == BUTTON_MODELS && ui->panel == SC_PHONE3D_PANEL_MODELS)
            || (i == BUTTON_SKINS && ui->panel == SC_PHONE3D_PANEL_SKINS)
            || (i == BUTTON_SETTINGS
                    && ui->panel == SC_PHONE3D_PANEL_SETTINGS)
            || (i == BUTTON_TILT && ui->panel == SC_PHONE3D_PANEL_TILT)
            || (i == BUTTON_SHOWCASE
                    && ui->panel == SC_PHONE3D_PANEL_SHOWCASE)
            || (i == BUTTON_TOOLS && ui->panel == SC_PHONE3D_PANEL_LIST)
            || (i == BUTTON_MOVE && ui->pressed == HIT_BUTTON + i);
        bool recording = i == BUTTON_RECORD && ui->recording_since;
        float cx = r.x + r.w / 2;
        float cy = r.y + r.h / 2;
        if (recording) {
            fill_rect(renderer, r, r.w / 2, rgba(0.95f, 0.27f, 0.33f, 1));
            // a square, to stop
            float s = 0.32f * r.w;
            SDL_FRect stop = {cx - s / 2, cy - s / 2, s, s};
            fill_rect(renderer, stop, 0.2f * s, rgba(1, 1, 1, 1));
            if (ui->hover == HIT_BUTTON + i) {
                tip = i;
            }
            continue;
        }
        if (active) {
            SDL_FRect halo = r;
            struct paint aura = solid(fade(ui->accent, 0.45f));
            aura.soft = 5 * u;
            paint_rect(renderer, halo, r.w / 2, &aura);
            struct paint fill =
                gradient(get_accent_shade(ui, -0.05f, 1),
                         get_accent_shade(ui, 0.12f, 0.85f));
            paint_rect(renderer, r, r.w / 2, &fill);
        } else if (glow > 0) {
            float grow = 0.6f * u * glow;
            SDL_FRect halo = {r.x - grow, r.y - grow, r.w + 2 * grow,
                              r.h + 2 * grow};
            SDL_FColor color = i == BUTTON_CLOSE
                             ? rgba(0.95f, 0.27f, 0.33f, glow)
                             : rgba(1, 1, 1, 0.16f * glow);
            fill_rect(renderer, halo, halo.w / 2, color);
        }
        float size = (0.48f + 0.07f * glow) * r.w;
        draw_icon(renderer, i, ui->fullscreen, cx, cy, size,
                  rgba(1, 1, 1, active ? 1 : 0.82f + 0.18f * glow));

        if (ui->hover == HIT_BUTTON + i) {
            tip = i;
        }
    }

    if (ui->recording_since) {
        // always show the duration
        unsigned seconds = (SDL_GetTicks() - ui->recording_since) / 1000;
        char label[32];
        SDL_snprintf(label, sizeof(label), "%s%u:%02u",
                     tip == BUTTON_RECORD ? "Stop " : "", seconds / 60,
                     seconds % 60);
        render_tip(renderer, &dock, BUTTON_RECORD, label, 1);
    }
    if (tip >= 0 && (tip != BUTTON_RECORD || !ui->recording_since)) {
        // the name of the hovered button
        const char *label = tip == BUTTON_FULLSCREEN && ui->fullscreen
                          ? "Exit full screen"
                          : tip == BUTTON_ROTATE && ui->phone->landscape
                          ? "Portrait" : BUTTON_LABELS[tip];
        render_tip(renderer, &dock, tip, label,
                   ease_out(ui->glow[tip]));
    }
}

void
sc_phone3d_ui_render(void *data, SDL_Renderer *renderer) {
    struct sc_phone3d_ui *ui = data;
    if (!ui->unit) {
        return;
    }

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

    render_keys(ui, renderer);
    if (ui->panel != SC_PHONE3D_PANEL_NONE) {
        render_sheet(ui, renderer);
    }
    render_bar(ui, renderer);
    render_dock(ui, renderer);
    render_toast(ui, renderer);
}

static bool
is_dragging_slider(const struct sc_phone3d_ui *ui) {
    return ui->pressed >= HIT_SLIDER && ui->pressed < HIT_SLIDER + SLIDER_COUNT;
}

bool
sc_phone3d_ui_captures(const struct sc_phone3d_ui *ui, float x, float y) {
    return is_dragging_slider(ui) || hit(ui, x, y) != HIT_NONE;
}

// rotate the phone according to the slider being dragged
static void
drag_slider(struct sc_phone3d_ui *ui, float x) {
    assert(is_dragging_slider(ui));
    enum slider slider = ui->pressed - HIT_SLIDER;
    SDL_FRect sheet = get_sheet(ui);
    SDL_FRect r = get_slider(ui, &sheet, slider);
    float angle = (2 * clamp01((x - r.x) / r.w) - 1) * SLIDERS[slider].max;
    if (fabsf(angle) < 3 * PI / 180) {
        angle = 0; // easy to put straight
    }
    ui->turning = false;
    if (slider == SLIDER_YAW) {
        ui->phone->yaw = angle;
    } else {
        ui->phone->pitch = angle;
    }
}

// try on the hovered card or color
static void
update_preview(struct sc_phone3d_ui *ui) {
    ui->preview_model = SC_PHONE3D_NO_PREVIEW;
    ui->preview_skin = SC_PHONE3D_NO_PREVIEW;
    ui->preview_color = SC_PHONE3D_NO_PREVIEW;
    if (ui->panel == SC_PHONE3D_PANEL_NONE
            || ui->panel == SC_PHONE3D_PANEL_LIST || ui->hover < HIT_SWATCH
            || (ui->hover >= HIT_ROW && ui->hover < HIT_CARD)) {
        return;
    }

    if (ui->hover < HIT_ROW) {
        ui->preview_color = ui->hover - HIT_SWATCH;
        ui->preview_skin = -1; // bare, to see the color
        return;
    }

    int card = ui->hover - HIT_CARD;
    if (ui->panel == SC_PHONE3D_PANEL_MODELS) {
        ui->preview_model = card;
    } else if (card <= ui->settings->skin_count) {
        ui->preview_skin = card - 1;
    }
}

bool
sc_phone3d_ui_hover(struct sc_phone3d_ui *ui, float x, float y) {
    if (is_dragging_slider(ui)) {
        if (x >= 0 || y >= 0) { // the pointer has not left the window
            drag_slider(ui, x);
        }
        return true;
    }

    int hover = hit(ui, x, y);
    // the backgrounds are not highlighted
    if (hover == HIT_DOCK) {
        hover = HIT_NONE;
    }
    // between two cards or two colors, keep the last one, not to flicker
    if (hover == HIT_SHEET && ui->panel == SC_PHONE3D_PANEL_LIST) {
        hover = HIT_NONE;
    } else if (hover == HIT_SHEET) {
        SDL_FRect sheet = get_sheet(ui);
        float at = (y - sheet.y) / ui->unit;
        bool among_cards = at >= CARDS_TOP && at < CARDS_TOP + CARD_HEIGHT;
        bool among_swatches = get_swatch_count(ui)
                && fabsf(at - SWATCHES_CENTER) <= SWATCH_SIZE / 2;
        bool keep = (among_cards && ui->hover >= HIT_CARD)
                 || (among_swatches && ui->hover >= HIT_SWATCH
                                    && ui->hover < HIT_ROW);
        hover = keep ? ui->hover : HIT_NONE;
    }
    if (hover == ui->hover) {
        return false;
    }
    ui->hover = hover;
    if (!ui->stepped_at) {
        ui->stepped_at = SDL_GetTicks();
    }
    update_preview(ui);
    return true;
}

bool
sc_phone3d_ui_press(struct sc_phone3d_ui *ui, float x, float y) {
    ui->pressed = hit(ui, x, y);
    if (is_dragging_slider(ui)) {
        drag_slider(ui, x);
    }
    return ui->pressed == HIT_DOCK || ui->pressed == HIT_BUTTON + BUTTON_MOVE;
}

void
sc_phone3d_ui_end_move(struct sc_phone3d_ui *ui, bool moved) {
    if (!moved && ui->pressed == HIT_BUTTON + BUTTON_MOVE) {
        sc_phone3d_ui_show_toast(ui, "Hold and drag to move");
    }
    ui->pressed = HIT_NONE;
}

static void
turn_to(struct sc_phone3d_ui *ui, float yaw, float pitch) {
    ui->turning = true;
    ui->turn_at = SDL_GetTicks();
    ui->from_yaw = ui->phone->yaw;
    ui->from_pitch = ui->phone->pitch;
    // by the shortest way
    ui->to_yaw = ui->from_yaw + remainderf(yaw - ui->from_yaw, 2 * PI);
    ui->to_pitch = pitch;
}

// is it a panel to try things on, showing the back of the phone?
static bool
shows_back(enum sc_phone3d_panel panel) {
    return panel == SC_PHONE3D_PANEL_MODELS || panel == SC_PHONE3D_PANEL_SKINS;
}

static void
open_panel(struct sc_phone3d_ui *ui, enum sc_phone3d_panel panel) {
    if (!shows_back(panel)) {
        // turn the phone back
        sc_phone3d_ui_close_panel(ui);
    } else if (!shows_back(ui->panel)) {
        // the view to come back to
        ui->saved_yaw = ui->turning ? ui->to_yaw : ui->phone->yaw;
        ui->saved_pitch = ui->turning ? ui->to_pitch : ui->phone->pitch;
        turn_to(ui, TRY_ON_YAW, TRY_ON_PITCH);
    }
    ui->panel = panel;
    ui->opened_at = SDL_GetTicks();
    ui->scroll = 0;
    ui->scroll_target = 0;

    // show the chosen card
    if (ui->unit) {
        float at = (get_selected_card(ui) - 1) * (CARD_WIDTH + CARD_GAP);
        ui->scroll_target = fminf(get_max_scroll(ui), fmaxf(0, at));
        ui->scroll = ui->scroll_target;
    }
}

struct sc_phone3d_bar *
sc_phone3d_ui_open_bar(struct sc_phone3d_ui *ui, const char *title) {
    struct sc_phone3d_bar *bar = &ui->bar;
    bool top = bar->top; // where the user left it
    memset(bar, 0, sizeof(*bar));
    bar->shown = true;
    bar->top = top;
    bar->color = -1;
    SDL_utf8strlcpy(bar->title, title, sizeof(bar->title));
    sc_phone3d_ui_close_panel(ui);
    ui->hover = HIT_NONE;
    ui->pressed = HIT_NONE;
    return bar;
}

void
sc_phone3d_ui_close_bar(struct sc_phone3d_ui *ui) {
    ui->bar.shown = false;
    ui->hover = HIT_NONE;
    ui->pressed = HIT_NONE;
}

void
sc_phone3d_ui_open_list(struct sc_phone3d_ui *ui) {
    if (ui->panel != SC_PHONE3D_PANEL_LIST) {
        open_panel(ui, SC_PHONE3D_PANEL_LIST);
    }
    ui->scroll = 0;
    ui->scroll_target = 0;
    // the content under the pointer has changed
    ui->hover = HIT_NONE;
    ui->pressed = HIT_NONE;
}

void
sc_phone3d_ui_open_showcase(struct sc_phone3d_ui *ui) {
    open_panel(ui, SC_PHONE3D_PANEL_SHOWCASE);
    // the content under the pointer has changed
    ui->hover = HIT_NONE;
    ui->pressed = HIT_NONE;
}

void
sc_phone3d_ui_close_panel(struct sc_phone3d_ui *ui) {
    if (ui->panel == SC_PHONE3D_PANEL_NONE) {
        return;
    }
    bool back = shows_back(ui->panel);
    ui->panel = SC_PHONE3D_PANEL_NONE;
    update_preview(ui);
    if (!back) {
        return;
    }

    // unless the phone has been rotated since, restore the view
    float yaw = ui->turning ? ui->to_yaw : ui->phone->yaw;
    float pitch = ui->turning ? ui->to_pitch : ui->phone->pitch;
    if (fabsf(remainderf(yaw - TRY_ON_YAW, 2 * PI)) < 0.01f
            && fabsf(pitch - TRY_ON_PITCH) < 0.01f) {
        turn_to(ui, ui->saved_yaw, ui->saved_pitch);
    }
}

static void
toggle_panel(struct sc_phone3d_ui *ui, enum sc_phone3d_panel panel) {
    if (ui->panel == panel) {
        sc_phone3d_ui_close_panel(ui);
    } else {
        open_panel(ui, panel);
    }
}

void
sc_phone3d_ui_flip(struct sc_phone3d_ui *ui) {
    float yaw = ui->turning ? ui->to_yaw : ui->phone->yaw;
    bool front = cosf(yaw) >= 0;
    turn_to(ui, front ? PI : 0, 0);
}

void
sc_phone3d_ui_interrupt_turn(struct sc_phone3d_ui *ui) {
    ui->turning = false;
}

struct sc_phone3d_action
sc_phone3d_ui_release(struct sc_phone3d_ui *ui, float x, float y) {
    struct sc_phone3d_action action = {SC_PHONE3D_ACTION_NONE, 0};
    int pressed = ui->pressed;
    ui->pressed = HIT_NONE;
    if (pressed == HIT_NONE || pressed != hit(ui, x, y)) {
        return action;
    }

    if (pressed == HIT_CLOSE_SHEET) {
        sc_phone3d_ui_close_panel(ui);
    } else if (pressed >= HIT_LIST_ITEM) {
        int id = pressed - HIT_LIST_ITEM;
        action.type = id % 2 ? SC_PHONE3D_ACTION_LIST_ITEM_BUTTON
                             : SC_PHONE3D_ACTION_LIST_ITEM;
        action.index = id / 2;
    } else if (pressed >= HIT_BAR_COLOR) {
        action.type = SC_PHONE3D_ACTION_BAR_COLOR;
        action.index = pressed - HIT_BAR_COLOR;
    } else if (pressed >= HIT_BAR_BUTTON) {
        action.type = SC_PHONE3D_ACTION_BAR_BUTTON;
        action.index = pressed - HIT_BAR_BUTTON;
    } else if (pressed == HIT_BAR) {
        ui->bar.top = !ui->bar.top;
    } else if (pressed >= HIT_LIST_BUTTON) {
        action.type = SC_PHONE3D_ACTION_LIST_BUTTON;
        action.index = pressed - HIT_LIST_BUTTON;
    } else if (pressed == HIT_LIST_CANCEL) {
        action.type = SC_PHONE3D_ACTION_LIST_CANCEL;
    } else if (pressed == HIT_LIST_BACK) {
        action.type = SC_PHONE3D_ACTION_LIST_BACK;
    } else if (pressed >= HIT_CARD) {
        int card = pressed - HIT_CARD;
        if (ui->panel == SC_PHONE3D_PANEL_MODELS) {
            action.type = SC_PHONE3D_ACTION_SELECT_MODEL;
            action.index = card;
        } else if (card == ui->settings->skin_count + 1) {
            action.type = SC_PHONE3D_ACTION_ADD_SKIN;
        } else {
            action.type = SC_PHONE3D_ACTION_SELECT_SKIN;
            action.index = card - 1;
        }
    } else if (pressed == HIT_RECORD_SHOWCASE) {
        sc_phone3d_ui_close_panel(ui);
        action.type = SC_PHONE3D_ACTION_TOGGLE_SHOWCASE;
    } else if (pressed >= HIT_BACKGROUND) {
        action.type = SC_PHONE3D_ACTION_SHOWCASE_BACKGROUND;
        action.index = pressed - HIT_BACKGROUND;
    } else if (pressed >= HIT_OPTION) {
        action.type = OPTIONS[pressed - HIT_OPTION].action;
        action.index = OPTIONS[pressed - HIT_OPTION].value;
    } else if (pressed >= HIT_VIEW) {
        int view = pressed - HIT_VIEW;
        turn_to(ui, VIEWS[view].yaw, VIEWS[view].pitch);
    } else if (pressed >= HIT_SLIDER) {
        // already applied
    } else if (pressed == HIT_TOAST) {
        ui->toast_at = 0;
        action.type = SC_PHONE3D_ACTION_OPEN_CAPTURES;
    } else if (pressed == HIT_OPEN_CAPTURES) {
        action.type = SC_PHONE3D_ACTION_OPEN_CAPTURES;
    } else if (pressed == HIT_CHOOSE_CAPTURES) {
        action.type = SC_PHONE3D_ACTION_CHOOSE_CAPTURES;
    } else if (pressed >= HIT_ROW) {
        action.type = SC_PHONE3D_ACTION_TOGGLE;
        action.index = pressed - HIT_ROW;
    } else if (pressed >= HIT_SWATCH) {
        action.type = SC_PHONE3D_ACTION_SELECT_COLOR;
        action.index = pressed - HIT_SWATCH;
    } else if (pressed >= HIT_BUTTON) {
        switch (pressed - HIT_BUTTON) {
            case BUTTON_MODELS:
                toggle_panel(ui, SC_PHONE3D_PANEL_MODELS);
                break;
            case BUTTON_SKINS:
                toggle_panel(ui, SC_PHONE3D_PANEL_SKINS);
                break;
            case BUTTON_FLIP:
                action.type = SC_PHONE3D_ACTION_FLIP;
                break;
            case BUTTON_TILT:
                toggle_panel(ui, SC_PHONE3D_PANEL_TILT);
                break;
            case BUTTON_SCREENSHOT:
                action.type = SC_PHONE3D_ACTION_SCREENSHOT;
                break;
            case BUTTON_RECORD:
                action.type = SC_PHONE3D_ACTION_TOGGLE_RECORDING;
                break;
            case BUTTON_SHOWCASE:
                toggle_panel(ui, SC_PHONE3D_PANEL_SHOWCASE);
                break;
            case BUTTON_ROTATE:
                action.type = SC_PHONE3D_ACTION_ROTATE;
                break;
            case BUTTON_FULLSCREEN:
                action.type = SC_PHONE3D_ACTION_FULLSCREEN;
                break;
            case BUTTON_TOOLS:
                if (ui->panel == SC_PHONE3D_PANEL_LIST) {
                    sc_phone3d_ui_close_panel(ui);
                } else {
                    // the list must be filled first
                    action.type = SC_PHONE3D_ACTION_OPEN_TOOLS;
                }
                break;
            case BUTTON_SETTINGS:
                toggle_panel(ui, SC_PHONE3D_PANEL_SETTINGS);
                break;
            case BUTTON_BACK:
                action.type = SC_PHONE3D_ACTION_BACK;
                break;
            case BUTTON_HOME:
                action.type = SC_PHONE3D_ACTION_HOME;
                break;
            case BUTTON_APP_SWITCH:
                action.type = SC_PHONE3D_ACTION_APP_SWITCH;
                break;
            default:
                action.type = SC_PHONE3D_ACTION_QUIT;
                break;
        }
    }
    return action;
}

void
sc_phone3d_ui_scroll(struct sc_phone3d_ui *ui, float steps) {
    if (ui->panel == SC_PHONE3D_PANEL_NONE || !ui->unit) {
        return;
    }

    float step = ui->panel == SC_PHONE3D_PANEL_LIST
               ? get_list_row_height(&ui->list) : (CARD_WIDTH + CARD_GAP) / 2;
    float target = ui->scroll_target + steps * step;
    ui->scroll_target = fminf(get_max_scroll(ui), fmaxf(0, target));
    if (!ui->stepped_at) {
        ui->stepped_at = SDL_GetTicks();
    }
}

void
sc_phone3d_ui_set_recording(struct sc_phone3d_ui *ui, bool recording) {
    ui->recording_since = recording ? SDL_GetTicks() : 0;
}

void
sc_phone3d_ui_show_toast(struct sc_phone3d_ui *ui, const char *text) {
    SDL_strlcpy(ui->toast, text, sizeof(ui->toast));
    ui->toast_at = SDL_GetTicks();
}

static float
get_glow_target(const struct sc_phone3d_ui *ui, int button) {
    return ui->hover == HIT_BUTTON + button;
}

bool
sc_phone3d_ui_is_animating(const struct sc_phone3d_ui *ui) {
    if (ui->turning) {
        return true;
    }
    for (int i = 0; i < BUTTON_COUNT; ++i) {
        if (ui->glow[i] != get_glow_target(ui, i)) {
            return true;
        }
    }
    for (int i = 0; i < SC_PHONE3D_TOGGLE_COUNT; ++i) {
        if (ui->switches[i] != ui->settings->toggles[i]) {
            return true;
        }
    }
    if (ui->toast_at) {
        uint64_t age = SDL_GetTicks() - ui->toast_at;
        if (age < TOAST_FADE || age > TOAST_DURATION - TOAST_FADE) {
            return true;
        }
    }
    if (ui->panel == SC_PHONE3D_PANEL_NONE) {
        return false;
    }
    uint64_t age = SDL_GetTicks() - ui->opened_at;
    uint64_t opening =
        60 + get_card_count(ui) * CARD_DELAY + OPEN_DURATION + 50;
    if (ui->panel == SC_PHONE3D_PANEL_LIST && ui->list.tiles) {
        opening += ui->list.count * TILE_DELAY;
    }
    return age < opening || ui->scroll != ui->scroll_target;
}

uint32_t
sc_phone3d_ui_get_step_delay(const struct sc_phone3d_ui *ui) {
    if (sc_phone3d_ui_is_animating(ui)) {
        return 15;
    }
    if (ui->panel == SC_PHONE3D_PANEL_SHOWCASE
            && ui->settings->showcase.motion != SC_SHOWCASE_MOTION_STILL) {
        return 30; // the preview moves
    }
    // the duration changes every second, and the message will fade out
    return ui->recording_since || ui->toast_at ? 200 : 0;
}

static float
step_to(float value, float target, float step) {
    return value < target ? fminf(target, value + step)
                          : fmaxf(target, value - step);
}

void
sc_phone3d_ui_step(struct sc_phone3d_ui *ui) {
    uint64_t now = SDL_GetTicks();
    float elapsed = ui->stepped_at ? MIN(now - ui->stepped_at, 50) : 16;
    ui->stepped_at = now;

    if (ui->turning) {
        float t = (float) (now - ui->turn_at) / TURN_DURATION;
        float e = ease_in_out(t);
        float yaw = ui->from_yaw + (ui->to_yaw - ui->from_yaw) * e;
        ui->phone->yaw = remainderf(yaw, 2 * PI);
        ui->phone->pitch =
            ui->from_pitch + (ui->to_pitch - ui->from_pitch) * e;
        ui->turning = t < 1;
    }

    float step = elapsed / GLOW_DURATION;
    for (int i = 0; i < BUTTON_COUNT; ++i) {
        ui->glow[i] = step_to(ui->glow[i], get_glow_target(ui, i), step);
    }
    for (int i = 0; i < SC_PHONE3D_TOGGLE_COUNT; ++i) {
        ui->switches[i] =
            step_to(ui->switches[i], ui->settings->toggles[i], step);
    }

    if (ui->toast_at && now - ui->toast_at >= TOAST_DURATION) {
        ui->toast_at = 0;
    }

    float remaining = ui->scroll_target - ui->scroll;
    ui->scroll += remaining * fminf(1, elapsed / 70);
    if (fabsf(ui->scroll_target - ui->scroll) < 0.05f) {
        ui->scroll = ui->scroll_target;
    }

    if (!sc_phone3d_ui_is_animating(ui)) {
        ui->stepped_at = 0;
    }
}
