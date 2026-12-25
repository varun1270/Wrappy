#include "annotations.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "util/log.h"

#define PI 3.14159265f
#define ROUND_POINTS 14
#define SPOT_POINTS 72

const char *const sc_annotation_tool_names[SC_ANNOTATION_TOOL_COUNT] = {
    "Pen", "Arrow", "Box", "Spotlight",
};

const float sc_annotation_colors[SC_ANNOTATION_COLORS][3] = {
    {1.00f, 0.23f, 0.27f},
    {1.00f, 0.80f, 0.16f},
    {0.20f, 0.82f, 0.42f},
    {0.20f, 0.60f, 1.00f},
    {1.00f, 1.00f, 1.00f},
};

void
sc_annotations_init(struct sc_annotations *annotations) {
    memset(annotations, 0, sizeof(*annotations));
}

void
sc_annotations_undo(struct sc_annotations *annotations) {
    if (annotations->count) {
        free(annotations->items[--annotations->count].points);
        annotations->drawing = false;
    }
}

void
sc_annotations_clear(struct sc_annotations *annotations) {
    while (annotations->count) {
        sc_annotations_undo(annotations);
    }
}

void
sc_annotations_destroy(struct sc_annotations *annotations) {
    sc_annotations_clear(annotations);
    free(annotations->items);
    SDL_DestroyTexture(annotations->target);
}

static bool
add_point(struct sc_annotation *item, SDL_FPoint p) {
    if (item->count == item->cap) {
        int cap = item->cap ? 2 * item->cap : 16;
        SDL_FPoint *points = realloc(item->points, cap * sizeof(*points));
        if (!points) {
            LOG_OOM();
            return false;
        }
        item->points = points;
        item->cap = cap;
    }
    item->points[item->count++] = p;
    return true;
}

bool
sc_annotations_begin(struct sc_annotations *annotations,
                     enum sc_annotation_tool tool, int color, SDL_FPoint p) {
    assert(color >= 0 && color < SC_ANNOTATION_COLORS);
    if (annotations->count == annotations->cap) {
        int cap = annotations->cap ? 2 * annotations->cap : 16;
        struct sc_annotation *items =
            realloc(annotations->items, cap * sizeof(*items));
        if (!items) {
            LOG_OOM();
            return false;
        }
        annotations->items = items;
        annotations->cap = cap;
    }
    struct sc_annotation item = {.tool = tool, .color = color};
    // at least two points, so that a click with the pen draws a dot
    if (!add_point(&item, p) || !add_point(&item, p)) {
        free(item.points);
        return false;
    }
    annotations->items[annotations->count++] = item;
    annotations->drawing = true;
    return true;
}

void
sc_annotations_move(struct sc_annotations *annotations, SDL_FPoint p) {
    if (!annotations->drawing) {
        return;
    }
    struct sc_annotation *item = &annotations->items[annotations->count - 1];
    if (item->tool == SC_ANNOTATION_PEN) {
        add_point(item, p); // on error, the line is only less precise
    } else {
        item->points[1] = p;
    }
}

void
sc_annotations_end(struct sc_annotations *annotations) {
    if (!annotations->drawing) {
        return;
    }
    const struct sc_annotation *item =
        &annotations->items[annotations->count - 1];
    const SDL_FPoint *p = item->points;
    bool tiny = fabsf(p[0].x - p[1].x) + fabsf(p[0].y - p[1].y) < 0.01f;
    if (item->tool != SC_ANNOTATION_PEN && tiny) {
        sc_annotations_undo(annotations); // just a click
    }
    annotations->drawing = false;
}

static void
fill_fan(SDL_Renderer *renderer, SDL_FPoint center, const SDL_FPoint *points,
         int count, SDL_FColor color) {
    SDL_Vertex vertices[ROUND_POINTS + 5];
    int indices[3 * (ROUND_POINTS + 4)];
    assert(count < (int) ARRAY_LEN(vertices));
    vertices[0] = (SDL_Vertex) {.position = center, .color = color};
    for (int i = 0; i < count; ++i) {
        vertices[i + 1] = (SDL_Vertex) {.position = points[i], .color = color};
        indices[3 * i] = 0;
        indices[3 * i + 1] = i + 1;
        indices[3 * i + 2] = (i + 1) % count + 1;
    }
    SDL_RenderGeometry(renderer, NULL, vertices, count + 1, indices, 3 * count);
}

static void
draw_disc(SDL_Renderer *renderer, SDL_FPoint c, float radius,
          SDL_FColor color) {
    SDL_FPoint points[ROUND_POINTS];
    for (int i = 0; i < ROUND_POINTS; ++i) {
        float a = 2 * PI * i / ROUND_POINTS;
        points[i].x = c.x + radius * cosf(a);
        points[i].y = c.y + radius * sinf(a);
    }
    fill_fan(renderer, c, points, ROUND_POINTS, color);
}

static void
draw_segment(SDL_Renderer *renderer, SDL_FPoint a, SDL_FPoint b, float width,
             SDL_FColor color) {
    float dx = b.x - a.x;
    float dy = b.y - a.y;
    float length = hypotf(dx, dy);
    if (length > 0.01f) {
        float nx = -dy / length * width / 2;
        float ny = dx / length * width / 2;
        SDL_FPoint points[] = {
            {a.x + nx, a.y + ny}, {b.x + nx, b.y + ny},
            {b.x - nx, b.y - ny}, {a.x - nx, a.y - ny},
        };
        SDL_FPoint center = {(a.x + b.x) / 2, (a.y + b.y) / 2};
        fill_fan(renderer, center, points, 4, color);
    }
    // round ends, which also join the segments
    draw_disc(renderer, a, width / 2, color);
    draw_disc(renderer, b, width / 2, color);
}

static void
draw_box(SDL_Renderer *renderer, SDL_FPoint a, SDL_FPoint b, float width,
         SDL_FColor color) {
    SDL_FPoint c = {b.x, a.y};
    SDL_FPoint d = {a.x, b.y};
    draw_segment(renderer, a, c, width, color);
    draw_segment(renderer, c, b, width, color);
    draw_segment(renderer, b, d, width, color);
    draw_segment(renderer, d, a, width, color);
}

// darken everything but the ellipse, with a soft edge
static void
draw_spotlight(SDL_Renderer *renderer, SDL_FPoint a, SDL_FPoint b,
               struct sc_size size) {
    SDL_FPoint c = {(a.x + b.x) / 2, (a.y + b.y) / 2};
    float rx = fmaxf(4, fabsf(b.x - a.x) / 2);
    float ry = fmaxf(4, fabsf(b.y - a.y) / 2);
    float soft = 0.02f * (size.width + size.height) / 2;
    float far = 2.f * (size.width + size.height);
    const SDL_FColor colors[] = {{0, 0, 0, 0}, {0, 0, 0, 0.62f},
                                 {0, 0, 0, 0.62f}};
    SDL_Vertex vertices[3 * SPOT_POINTS];
    int indices[12 * SPOT_POINTS];
    int n = 0;
    for (int i = 0; i < SPOT_POINTS; ++i) {
        float angle = 2 * PI * i / SPOT_POINTS;
        float x = cosf(angle);
        float y = sinf(angle);
        const SDL_FPoint points[] = {
            {c.x + rx * x, c.y + ry * y},
            {c.x + (rx + soft) * x, c.y + (ry + soft) * y},
            {c.x + (rx + far) * x, c.y + (ry + far) * y},
        };
        int next = (i + 1) % SPOT_POINTS;
        for (int j = 0; j < 3; ++j) {
            vertices[3 * i + j] = (SDL_Vertex) {
                .position = points[j], .color = colors[j],
            };
        }
        for (int j = 0; j < 2; ++j) {
            int corners[] = {3 * i + j, 3 * i + j + 1, 3 * next + j,
                             3 * next + j, 3 * i + j + 1, 3 * next + j + 1};
            memcpy(&indices[n], corners, sizeof(corners));
            n += 6;
        }
    }
    SDL_RenderGeometry(renderer, NULL, vertices, 3 * SPOT_POINTS, indices, n);
}

static void
draw(const struct sc_annotation *item, SDL_Renderer *renderer,
     struct sc_size size) {
    const float *rgb = sc_annotation_colors[item->color];
    SDL_FColor color = {rgb[0], rgb[1], rgb[2], 1};
    float width = 0.011f * MIN(size.width, size.height);
    SDL_FPoint a = {item->points[0].x * size.width,
                    item->points[0].y * size.height};
    SDL_FPoint b = {item->points[1].x * size.width,
                    item->points[1].y * size.height};
    switch (item->tool) {
        case SC_ANNOTATION_PEN:
            for (int i = 1; i < item->count; ++i) {
                b.x = item->points[i].x * size.width;
                b.y = item->points[i].y * size.height;
                draw_segment(renderer, a, b, width, color);
                a = b;
            }
            break;
        case SC_ANNOTATION_ARROW: {
            draw_segment(renderer, a, b, width, color);
            float angle = atan2f(b.y - a.y, b.x - a.x);
            float head = fminf(6 * width, 0.5f * hypotf(b.x - a.x, b.y - a.y));
            for (int side = -1; side <= 1; side += 2) {
                SDL_FPoint end = {b.x - head * cosf(angle + side * 0.6f),
                                  b.y - head * sinf(angle + side * 0.6f)};
                draw_segment(renderer, b, end, width, color);
            }
            break;
        }
        case SC_ANNOTATION_BOX:
            draw_box(renderer, a, b, width, color);
            break;
        case SC_ANNOTATION_SPOTLIGHT:
            draw_spotlight(renderer, a, b, size);
            break;
        default: {
            SDL_FRect r = {fminf(a.x, b.x), fminf(a.y, b.y), fabsf(b.x - a.x),
                           fabsf(b.y - a.y)};
            SDL_SetRenderDrawColorFloat(renderer, 0.2f, 0.6f, 1, 0.25f);
            SDL_RenderFillRect(renderer, &r);
            SDL_FColor blue = {0.2f, 0.6f, 1, 1};
            draw_box(renderer, a, b, width / 2, blue);
            break;
        }
    }
}

SDL_Texture *
sc_annotations_compose(struct sc_annotations *annotations,
                       SDL_Renderer *renderer, SDL_Texture *texture,
                       struct sc_size size) {
    if (!annotations->count || !size.width || !size.height) {
        return texture;
    }

    SDL_Texture *target = annotations->target;
    if (!target || target->w != size.width || target->h != size.height) {
        SDL_DestroyTexture(target);
        target = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                                   SDL_TEXTUREACCESS_TARGET, size.width,
                                   size.height);
        annotations->target = target;
        if (!target) {
            LOGW("Could not draw: %s", SDL_GetError());
            return texture;
        }
    }

    SDL_Texture *previous = SDL_GetRenderTarget(renderer);
    if (!SDL_SetRenderTarget(renderer, target)) {
        LOGW("Could not draw: %s", SDL_GetError());
        return texture;
    }
    SDL_BlendMode blend;
    SDL_GetRenderDrawBlendMode(renderer, &blend);
    SDL_FRect src = {0, 0, size.width, size.height};
    SDL_RenderTexture(renderer, texture, &src, NULL);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    // the spotlights are below the lines
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < annotations->count; ++i) {
            const struct sc_annotation *item = &annotations->items[i];
            if ((item->tool != SC_ANNOTATION_SPOTLIGHT) == pass) {
                draw(item, renderer, size);
            }
        }
    }
    SDL_SetRenderDrawBlendMode(renderer, blend);
    SDL_SetRenderTarget(renderer, previous);
    return target;
}
