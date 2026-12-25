#include "phone3d_paint.h"

#include <stdlib.h>
#include <string.h>

#include "util/log.h"
#include "util/thread.h"

#define CURVE_STEPS 8

static void
path_add(struct sc_path *path, float x, float y, bool start) {
    if (path->count == SC_PATH_CAPACITY) {
        return;
    }
    if (!path->count) {
        path->min_x = path->max_x = x;
        path->min_y = path->max_y = y;
    }
    path->min_x = fminf(path->min_x, x);
    path->max_x = fmaxf(path->max_x, x);
    path->min_y = fminf(path->min_y, y);
    path->max_y = fmaxf(path->max_y, y);
    path->x[path->count] = x;
    path->y[path->count] = y;
    path->start[path->count++] = start;
}

// SVG numbers may follow each other without any separator (".5-1.2.3")
static bool
read_number(const char **p, float *value) {
    while (**p == ' ' || **p == ',') {
        ++*p;
    }
    const char *s = *p;
    float sign = 1;
    if (*s == '-') {
        sign = -1;
        ++s;
    }
    float v = 0;
    float unit = 1;
    bool any = false;
    bool decimals = false;
    for (;; ++s) {
        if (*s >= '0' && *s <= '9') {
            v = v * 10 + (*s - '0');
            unit *= decimals ? 0.1f : 1;
            any = true;
        } else if (*s == '.' && !decimals) {
            decimals = true;
        } else {
            break;
        }
    }
    if (!any) {
        return false;
    }
    *p = s;
    *value = sign * v * unit;
    return true;
}

void
sc_path_parse(struct sc_path *path, const char *d) {
    path->count = 0;
    float x = 0, y = 0; // the current point
    float sx = 0, sy = 0; // the start of the contour
    float cx = 0, cy = 0; // the last control point
    char command = 'M';

    while (*d) {
        if (strchr("MmLlHhVvCcSsZz ", *d)) {
            if (*d != ' ') {
                command = *d;
            }
            ++d;
            if (command == 'z' || command == 'Z') {
                x = sx;
                y = sy;
            }
            continue;
        }

        bool relative = command >= 'a';
        float ox = relative ? x : 0;
        float oy = relative ? y : 0;
        float n[6];
        int count = strchr("Cc", command) ? 6
                  : strchr("Ss", command) ? 4
                  : strchr("HhVv", command) ? 1
                  : 2;
        for (int i = 0; i < count; ++i) {
            if (!read_number(&d, &n[i])) {
                return; // not expected in the paths above
            }
        }

        if (count >= 4) {
            float x0 = x;
            float y0 = y;
            float x1 = count == 6 ? ox + n[0] : 2 * x - cx;
            float y1 = count == 6 ? oy + n[1] : 2 * y - cy;
            cx = ox + n[count - 4];
            cy = oy + n[count - 3];
            x = ox + n[count - 2];
            y = oy + n[count - 1];
            for (int i = 1; i <= CURVE_STEPS; ++i) {
                float t = (float) i / CURVE_STEPS;
                float s = 1 - t;
                float a = s * s * s;
                float b = 3 * s * s * t;
                float c = 3 * s * t * t;
                float e = t * t * t;
                path_add(path, a * x0 + b * x1 + c * cx + e * x,
                         a * y0 + b * y1 + c * cy + e * y, false);
            }
            continue;
        }

        if (command == 'H' || command == 'h') {
            x = ox + n[0];
        } else if (command == 'V' || command == 'v') {
            y = oy + n[0];
        } else {
            x = ox + n[0];
            y = oy + n[1];
        }
        cx = x;
        cy = y;
        bool start = command == 'M' || command == 'm';
        path_add(path, x, y, start);
        if (start) {
            sx = x;
            sy = y;
            // the next points of a move are lines
            command = relative ? 'l' : 'L';
        }
    }
}

struct crossing {
    float x;
    int direction;
};

static int
compare_crossings(const void *pa, const void *pb) {
    const struct crossing *a = pa;
    const struct crossing *b = pb;
    return a->x < b->x ? -1 : a->x > b->x;
}

// Fill the path in a buffer of coverages (from 0 to 1), scaled to the given
// width and centered on (center_x, center_y), all in pixels
void
sc_path_fill(const struct sc_path *path, float *ink, int w, int h, float center_x,
          float center_y, float width) {
    #define SUBROWS 8
    #define MAX_CROSSINGS 64
    float zoom = width / (path->max_x - path->min_x);
    float ox = center_x - zoom * (path->min_x + path->max_x) / 2;
    float oy = center_y - zoom * (path->min_y + path->max_y) / 2;
    int first = fmaxf(0, floorf(oy + zoom * path->min_y));
    int last = fminf(h - 1, ceilf(oy + zoom * path->max_y));

    for (int sub = first * SUBROWS; sub < (last + 1) * SUBROWS; ++sub) {
        float y = ((sub + 0.5f) / SUBROWS - oy) / zoom;
        struct crossing crossings[MAX_CROSSINGS];
        int count = 0;
        int start = 0;
        for (int i = 0; i < path->count && count < MAX_CROSSINGS; ++i) {
            if (path->start[i]) {
                start = i;
            }
            bool closing = i + 1 == path->count || path->start[i + 1];
            int j = closing ? start : i + 1;
            float y0 = path->y[i];
            float y1 = path->y[j];
            if ((y0 <= y) == (y1 <= y)) {
                continue;
            }
            float t = (y - y0) / (y1 - y0);
            float x = path->x[i] + t * (path->x[j] - path->x[i]);
            crossings[count].x = ox + zoom * x;
            crossings[count++].direction = y1 > y0 ? 1 : -1;
        }
        qsort(crossings, count, sizeof(*crossings), compare_crossings);

        int winding = 0;
        for (int i = 0; i + 1 < count; ++i) {
            winding += crossings[i].direction;
            if (!winding) {
                continue;
            }
            float from = fmaxf(0, crossings[i].x);
            float to = fminf(w, crossings[i + 1].x);
            for (int px = from; px < to; ++px) {
                float covered = fminf(px + 1, to) - fmaxf(px, from);
                ink[(sub / SUBROWS) * w + px] += covered / SUBROWS;
            }
        }
    }
}


bool
sc_canvas_init(struct sc_canvas *canvas, struct sc_box area, float density) {
    canvas->w = (area.x1 - area.x0) * density;
    canvas->h = (area.y1 - area.y0) * density;
    canvas->density = density;
    canvas->left = area.x0;
    canvas->top = area.y0;
    canvas->clipped = false;
    size_t count = (size_t) canvas->w * canvas->h;
    canvas->pixels = calloc(count, sizeof(*canvas->pixels));
    canvas->ink = calloc(count, sizeof(*canvas->ink));
    if (!canvas->pixels || !canvas->ink) {
        LOG_OOM();
        sc_canvas_destroy(canvas);
        return false;
    }
    return true;
}

void
sc_canvas_destroy(struct sc_canvas *canvas) {
    free(canvas->pixels);
    free(canvas->ink);
}

void
sc_canvas_set_clip(struct sc_canvas *canvas, struct sc_box box, float radius) {
    canvas->clipped = true;
    canvas->clip = box;
    canvas->clip_radius = radius;
}

void
sc_canvas_reset_clip(struct sc_canvas *canvas) {
    canvas->clipped = false;
}

static float
get_box_distance(const struct sc_box *box, float radius, float x, float y) {
    return get_rect_distance(x - (box->x0 + box->x1) / 2,
                             y - (box->y0 + box->y1) / 2,
                             (box->x1 - box->x0) / 2, (box->y1 - box->y0) / 2,
                             radius, 2);
}

struct area {
    int x0, y0, x1, y1;
};

// the pixels of a box, extended by a margin
static struct area
get_area(const struct sc_canvas *canvas, struct sc_box box, float margin) {
    float d = canvas->density;
    margin += 1 / d;
    struct area area = {
        .x0 = fmaxf(0, floorf((box.x0 - margin - canvas->left) * d)),
        .y0 = fmaxf(0, floorf((box.y0 - margin - canvas->top) * d)),
        .x1 = fminf(canvas->w, ceilf((box.x1 + margin - canvas->left) * d)),
        .y1 = fminf(canvas->h, ceilf((box.y1 + margin - canvas->top) * d)),
    };
    return area;
}

// for each pixel of an area: its index i, and its position (x, y)
#define FOR_PIXELS(CANVAS, AREA) \
    for (int py = (AREA).y0; py < (AREA).y1; ++py) \
        for (int px = (AREA).x0, i = py * (CANVAS)->w + px; px < (AREA).x1; \
                ++px, ++i)

#define GET_X(CANVAS) ((CANVAS)->left + (px + 0.5f) / (CANVAS)->density)
#define GET_Y(CANVAS) ((CANVAS)->top + (py + 0.5f) / (CANVAS)->density)

// how much of a pixel is in a shape, from the distance to its edge
static inline float
get_cover(const struct sc_canvas *canvas, float distance) {
    return clamp01(0.5f - distance * canvas->density);
}

static float
get_clip_cover(const struct sc_canvas *canvas, float x, float y) {
    if (!canvas->clipped) {
        return 1;
    }
    return get_cover(canvas, get_box_distance(&canvas->clip,
                                              canvas->clip_radius, x, y));
}

struct apply_task {
    struct sc_canvas *canvas;
    struct area rows;
    struct rgb (*apply)(struct rgb color, float x, float y,
                        const void *userdata);
    const void *userdata;
};

static int
run_apply_task(void *data) {
    const struct apply_task *task = data;
    struct sc_canvas *canvas = task->canvas;
    FOR_PIXELS(canvas, task->rows) {
        canvas->pixels[i] = task->apply(canvas->pixels[i], GET_X(canvas),
                                        GET_Y(canvas), task->userdata);
    }
    return 0;
}

void
sc_canvas_apply(struct sc_canvas *canvas,
                struct rgb (*apply)(struct rgb color, float x, float y,
                                    const void *userdata),
                const void *userdata) {
    // by bands of rows, in parallel
    #define APPLY_THREADS 6
    struct apply_task tasks[APPLY_THREADS];
    sc_thread threads[APPLY_THREADS];
    bool started[APPLY_THREADS] = {false};
    for (int i = 0; i < APPLY_THREADS; ++i) {
        tasks[i] = (struct apply_task) {
            .canvas = canvas,
            .rows = {0, i * canvas->h / APPLY_THREADS, canvas->w,
                     (i + 1) * canvas->h / APPLY_THREADS},
            .apply = apply,
            .userdata = userdata,
        };
        // the last band is painted here, like those without a thread
        started[i] = i < APPLY_THREADS - 1
                  && sc_thread_create(&threads[i], run_apply_task,
                                      "wrappy-paint", &tasks[i]);
        if (!started[i]) {
            run_apply_task(&tasks[i]);
        }
    }
    for (int i = 0; i < APPLY_THREADS; ++i) {
        if (started[i]) {
            sc_thread_join(&threads[i], NULL);
        }
    }
}

static inline void
blend(struct sc_canvas *canvas, int i, float x, float y, struct rgb color,
      float alpha) {
    if (alpha > 0) {
        alpha *= get_clip_cover(canvas, x, y);
        canvas->pixels[i] = mix(canvas->pixels[i], color, alpha);
    }
}

void
sc_canvas_fill_box(struct sc_canvas *canvas, struct sc_box box, float radius,
                   struct rgb color, float alpha) {
    struct area area = get_area(canvas, box, 0);
    FOR_PIXELS(canvas, area) {
        float x = GET_X(canvas);
        float y = GET_Y(canvas);
        float d = get_box_distance(&box, radius, x, y);
        blend(canvas, i, x, y, color, alpha * get_cover(canvas, d));
    }
}

void
sc_canvas_draw_box(struct sc_canvas *canvas, struct sc_box box, float radius,
                   float width, struct rgb color, float alpha) {
    // a line thinner than a pixel is a lighter one
    float min = 1 / canvas->density;
    if (width < min) {
        alpha *= width / min;
        width = min;
    }
    struct area area = get_area(canvas, box, width / 2);
    FOR_PIXELS(canvas, area) {
        float x = GET_X(canvas);
        float y = GET_Y(canvas);
        float d = fabsf(get_box_distance(&box, radius, x, y)) - width / 2;
        blend(canvas, i, x, y, color, alpha * get_cover(canvas, d));
    }
}

static struct sc_box
get_circle_box(float x, float y, float radius) {
    struct sc_box box = {x - radius, y - radius, x + radius, y + radius};
    return box;
}

void
sc_canvas_fill_circle(struct sc_canvas *canvas, float x, float y, float radius,
                      struct rgb color, float alpha) {
    sc_canvas_fill_box(canvas, get_circle_box(x, y, radius), radius, color,
                       alpha);
}

void
sc_canvas_draw_circle(struct sc_canvas *canvas, float x, float y, float radius,
                      float width, struct rgb color, float alpha) {
    sc_canvas_draw_box(canvas, get_circle_box(x, y, radius), radius, width,
                       color, alpha);
}

void
sc_canvas_draw_ribs(struct sc_canvas *canvas, struct sc_box box, float radius,
                    float pitch, bool vertical, float amount) {
    struct area area = get_area(canvas, box, 0);
    FOR_PIXELS(canvas, area) {
        float x = GET_X(canvas);
        float y = GET_Y(canvas);
        float cover = get_cover(canvas, get_box_distance(&box, radius, x, y))
                    * get_clip_cover(canvas, x, y);
        float phase = (vertical ? x - box.x0 : y - box.y0) / pitch;
        float wave = cosf(2 * 3.14159265f * phase);
        canvas->pixels[i] = lighten(canvas->pixels[i], cover * amount * wave);
    }
}

void
sc_canvas_shade_box(struct sc_canvas *canvas, struct sc_box box, float radius,
                    float blur, float factor) {
    struct area area = get_area(canvas, box, blur);
    FOR_PIXELS(canvas, area) {
        float x = GET_X(canvas);
        float y = GET_Y(canvas);
        float d = get_box_distance(&box, radius, x, y);
        float shadow = (1 - smooth(-blur, blur, d))
                     * get_clip_cover(canvas, x, y);
        canvas->pixels[i] = scale(canvas->pixels[i],
                                  1 + (factor - 1) * shadow);
    }
}

void
sc_canvas_add_spot(struct sc_canvas *canvas, float x, float y, float radius,
                   struct rgb light) {
    struct area area = get_area(canvas, get_circle_box(x, y, radius), 0);
    FOR_PIXELS(canvas, area) {
        float sx = GET_X(canvas);
        float sy = GET_Y(canvas);
        add_light(&canvas->pixels[i], light.r, light.g, light.b,
                  spot(sx, sy, x, y, radius) * get_clip_cover(canvas, sx, sy));
    }
}

void
sc_canvas_add_arc(struct sc_canvas *canvas, float x, float y, float radius,
                  float width, float angle, float power, struct rgb light) {
    float nx = cosf(angle * 3.14159265f / 180);
    float ny = sinf(angle * 3.14159265f / 180);
    struct area area =
        get_area(canvas, get_circle_box(x, y, radius), 3 * width);
    FOR_PIXELS(canvas, area) {
        float sx = GET_X(canvas);
        float sy = GET_Y(canvas);
        float dx = sx - x;
        float dy = sy - y;
        float r = hypotf(dx, dy);
        float facing = r > 0 ? fmaxf(0, (dx * nx + dy * ny) / r) : 0;
        add_light(&canvas->pixels[i], light.r, light.g, light.b,
                  bump(r - radius, width) * powf(facing, power)
                      * get_clip_cover(canvas, sx, sy));
    }
}

struct rgb
sc_lens_get_color(const struct sc_lens *lens, float x, float y, float pixel) {
    float radius = fmaxf(lens->radius, 0.001f);
    float r = hypotf(x, y) / radius;
    float facing = r > 0 ? -(x + y) / (radius * r * 1.41421f) : 0;
    float high = fmaxf(0, facing), low = fmaxf(0, -facing);
    float width = fmaxf(0.035f, pixel / radius);
    struct rgb color = {8, 9, 15};
    color = lighten(color, 10 * smooth(0.48f, 1, r));
    // Successive rims and coating reflections suggest elements at different depths.
    add_light(&color, lens->high.r, lens->high.g, lens->high.b,
              0.40f * bump(r - 0.80f, 0.13f) * high * high);
    add_light(&color, lens->low.r, lens->low.g, lens->low.b,
              0.45f * bump(r - 0.68f, 0.13f) * low * low);
    color = lighten(color, -8 * bump(r - 0.53f, width));
    add_light(&color, lens->high.r, lens->high.g, lens->high.b,
              0.23f * bump(r - 0.42f, 0.10f) * high);
    add_light(&color, lens->low.r, lens->low.g, lens->low.b,
              0.18f * spot(x / radius, y / radius, 0.24f, 0.22f, 0.30f));
    color = mix((struct rgb) {4, 5, 9}, color,
                smooth(0.18f, 0.30f, r));
    add_light(&color, 110, 120, 135,
              spot(x / radius, y / radius, -0.23f, -0.24f, 0.16f));
    return color;
}

void
sc_canvas_draw_lens(struct sc_canvas *canvas, float x, float y,
                    const struct sc_lens *lens) {
    float pixel = 1 / canvas->density;
    struct area area =
        get_area(canvas, get_circle_box(x, y, lens->radius), pixel);
    FOR_PIXELS(canvas, area) {
        float sx = GET_X(canvas);
        float sy = GET_Y(canvas);
        float cover = get_cover(canvas, hypotf(sx - x, sy - y) - lens->radius)
                    * get_clip_cover(canvas, sx, sy);
        if (cover > 0) {
            struct rgb color =
                sc_lens_get_color(lens, sx - x, sy - y, pixel);
            canvas->pixels[i] = mix(canvas->pixels[i], color, cover);
        }
    }
}

// Add a segment to the ink. Its ends are flat if they are not joined to another
// one.
static void
add_segment(struct sc_canvas *canvas, float x0, float y0, float x1, float y1,
            float width, bool flat0, bool flat1, struct sc_box *bounds) {
    float half = fmaxf(width, 1 / canvas->density) / 2;
    float ink = fminf(1, width * canvas->density);
    struct sc_box box = {fminf(x0, x1), fminf(y0, y1), fmaxf(x0, x1),
                         fmaxf(y0, y1)};
    bounds->x0 = fminf(bounds->x0, box.x0);
    bounds->y0 = fminf(bounds->y0, box.y0);
    bounds->x1 = fmaxf(bounds->x1, box.x1);
    bounds->y1 = fmaxf(bounds->y1, box.y1);

    float length = hypotf(x1 - x0, y1 - y0);
    float ux = length > 0 ? (x1 - x0) / length : 1;
    float uy = length > 0 ? (y1 - y0) / length : 0;
    struct area area = get_area(canvas, box, half);
    FOR_PIXELS(canvas, area) {
        float dx = GET_X(canvas) - x0;
        float dy = GET_Y(canvas) - y0;
        float along = dx * ux + dy * uy;
        float across = fabsf(dy * ux - dx * uy);
        float d = across - half;
        if (along < 0) {
            d = flat0 ? fmaxf(d, -along) : hypotf(along, across) - half;
        } else if (along > length) {
            d = flat1 ? fmaxf(d, along - length)
                      : hypotf(along - length, across) - half;
        }
        canvas->ink[i] = fmaxf(canvas->ink[i], ink * get_cover(canvas, d));
    }
}

static struct sc_box
get_empty_bounds(void) {
    struct sc_box box = {1e9f, 1e9f, -1e9f, -1e9f};
    return box;
}

// blend the ink on the canvas, and erase it
static void
use_ink(struct sc_canvas *canvas, struct sc_box bounds, float width,
        struct rgb color, float alpha) {
    if (bounds.x0 > bounds.x1) {
        return;
    }
    struct area area = get_area(canvas, bounds, width / 2 + 1);
    FOR_PIXELS(canvas, area) {
        blend(canvas, i, GET_X(canvas), GET_Y(canvas), color,
              alpha * canvas->ink[i]);
        canvas->ink[i] = 0;
    }
}

void
sc_canvas_draw_line(struct sc_canvas *canvas, float x0, float y0, float x1,
                    float y1, float width, struct rgb color, float alpha) {
    struct sc_box bounds = get_empty_bounds();
    add_segment(canvas, x0, y0, x1, y1, width, true, true, &bounds);
    use_ink(canvas, bounds, width, color, alpha);
}

static void
place(const struct sc_placement *at, float *x, float *y) {
    float u = (*x - at->slant * *y) * at->scale_x;
    float v = *y * at->scale_y;
    float c = cosf(at->angle * 3.14159265f / 180);
    float s = sinf(at->angle * 3.14159265f / 180);
    *x = at->x + c * u - s * v;
    *y = at->y + s * u + c * v;
}

void
sc_canvas_draw_path(struct sc_canvas *canvas, const char *d,
                    const struct sc_placement *at, float width, bool round,
                    struct rgb color, float alpha) {
    struct sc_path *path = malloc(sizeof(*path));
    if (!path) {
        LOG_OOM();
        return;
    }
    sc_path_parse(path, d);
    struct sc_box bounds = get_empty_bounds();
    for (int k = 0; k + 1 < path->count; ++k) {
        if (path->start[k + 1]) {
            continue;
        }
        float x0 = path->x[k];
        float y0 = path->y[k];
        float x1 = path->x[k + 1];
        float y1 = path->y[k + 1];
        place(at, &x0, &y0);
        place(at, &x1, &y1);
        bool last = k + 2 == path->count || path->start[k + 2];
        add_segment(canvas, x0, y0, x1, y1, width, !round && path->start[k],
                    !round && last, &bounds);
    }
    use_ink(canvas, bounds, width, color, alpha);
    free(path);
}

// The lines of the characters: the points of each line are pairs of digits, the
// column (from 0 to 4) then the row (from 0 to 6, more below the base line)
static const char *
get_glyph(char c) {
    static const char *const letters[] = {
        "062046 1434", "06003041423303 3344453606", "4130100105163645",
        "003041453606 0600", "40000646 0333", "400006 0333",
        "41301001051636454323", "0006 4046 0343", "2026", "4045361605",
        "0006 4003 1246", "000646", "0600244046", "06004640",
        "103041453616050110", "06003041423303", "103041453616050110 2446",
        "06003041423303 2346", "413010010213334445361605", "0040 2026",
        "000516364540", "002640", "0016243640", "0046 4006", "002340 2326",
        "00400646",
    };
    static const char *const digits[] = {
        "103041453616050110", "112026", "01103041420646",
        "01103041423313 334445361605", "36300444", "4000023243453606",
        "30100105163645443303", "004016",
        "103041423313020110 133344453616050413", "43130201103041453616",
    };
    static const char *const small[] = {
        "12324346 441405163645", "0006 0312324345361605", "421203051646",
        "4046 4332120305163645", "044443321203051646", "302126 0242",
        "4248371707 4332120305163645", "0006 0312324346", "2226 2020",
        "2227 2020", "0006 4204 1346", "2026", "0206 03122326 23324346",
        "0206 0312324346", "123243453616050312", "0208 0312324345361605",
        "4248 4332120305163645", "0206 03123242", "4212031334453606",
        "20253646 0242", "0205163645 4246", "022642", "0216243642",
        "0246 4206", "0226 4218", "02420646",
    };
    if (c >= 'A' && c <= 'Z') {
        return letters[c - 'A'];
    }
    if (c >= 'a' && c <= 'z') {
        return small[c - 'a'];
    }
    if (c >= '0' && c <= '9') {
        return digits[c - '0'];
    }
    switch (c) {
        case '-':
            return "0333";
        case '.':
            return "2526";
        case ',':
            return "2517";
        case ':':
            return "2122 2526";
        case '/':
            return "0640";
        case '(':
            return "30212536";
        case ')':
            return "10212516";
        case '*':
            return "2125 0244 0442";
        default:
            return "";
    }
}

void
sc_canvas_draw_text(struct sc_canvas *canvas, const char *text,
                    const struct sc_placement *at, float advance, float width,
                    struct rgb color, float alpha) {
    struct sc_box bounds = get_empty_bounds();
    for (int k = 0; text[k]; ++k) {
        bool drawing = false;
        float px = 0;
        float py = 0;
        for (const char *p = get_glyph(text[k]); *p; ++p) {
            if (*p == ' ') {
                drawing = false;
                continue;
            }
            if (!p[1] || p[1] == ' ') {
                continue;
            }
            float x = k * advance + (p[0] - '0');
            float y = p[1] - '0';
            place(at, &x, &y);
            if (drawing) {
                add_segment(canvas, px, py, x, y, width, false, false, &bounds);
            }
            px = x;
            py = y;
            drawing = true;
            ++p;
        }
    }
    use_ink(canvas, bounds, width, color, alpha);
}
