#include "screen.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>

#include "events.h"
#include "icon.h"
#include "options.h"
#include "phone3d_capture.h"
#include "shortcut_mod.h"
#include "util/file.h"
#include "util/log.h"
#include "util/sdl.h"

#define SHOWCASE_FPS 60

#define DISPLAY_MARGINS 96

#define DOWNCAST(SINK) container_of(SINK, struct sc_screen, frame_sink)

#define PHONE3D_IMAGE_FILTERS "png;jpg;jpeg;webp"

// the size the window must fit: the content itself, or the 3D phone around it
static inline struct sc_size
get_layout_size(struct sc_screen *screen, struct sc_size content_size) {
    return screen->phone_3d
         ? sc_phone3d_get_footprint(&screen->phone, content_size)
         : content_size;
}

static void
set_aspect_ratio(struct sc_screen *screen, struct sc_size content_size) {
    assert(content_size.width && content_size.height);
    content_size = get_layout_size(screen, content_size);

    if (screen->window_aspect_ratio_lock) {
        float ar = (float) content_size.width / content_size.height;
        bool ok = SDL_SetWindowAspectRatio(screen->window, ar, ar);
        if (!ok) {
            LOGW("Could not set window aspect ratio: %s", SDL_GetError());
        }
    }
}

static inline struct sc_size
get_oriented_size(struct sc_size size, enum sc_orientation orientation) {
    struct sc_size oriented_size;
    if (sc_orientation_is_swap(orientation)) {
        oriented_size.width = size.height;
        oriented_size.height = size.width;
    } else {
        oriented_size.width = size.width;
        oriented_size.height = size.height;
    }
    return oriented_size;
}

static inline bool
is_windowed(struct sc_screen *screen) {
    return !(SDL_GetWindowFlags(screen->window) & (SDL_WINDOW_FULLSCREEN
                                                 | SDL_WINDOW_MINIMIZED
                                                 | SDL_WINDOW_MAXIMIZED));
}

static struct sc_size
sc_screen_get_window_size(struct sc_screen *screen) {
    return sc_sdl_get_window_size_in_pixels(screen->window);
}

static void
sc_screen_set_window_size(struct sc_screen *screen, struct sc_size size) {
    float density = sc_sdl_get_window_pixel_density(screen->window);
    // Round to the nearest integer
    size.width = MAX(1, size.width / density + 0.5f);
    size.height = MAX(1, size.height / density + 0.5f);

    sc_sdl_set_window_size(screen->window, size);
}

// get the preferred display bounds (i.e. the screen bounds with some margins)
static bool
sc_screen_get_preferred_display_bounds(struct sc_screen *screen,
                                       struct sc_size *bounds) {
    SDL_Rect rect;
    SDL_DisplayID display = SDL_GetPrimaryDisplay();
    if (!display) {
        LOGW("Could not get primary display: %s", SDL_GetError());
        return false;
    }

    bool ok = SDL_GetDisplayUsableBounds(display, &rect);
    if (!ok) {
        LOGW("Could not get display usable bounds: %s", SDL_GetError());
        return false;
    }

    float scale = sc_sdl_get_window_pixel_density(screen->window);
    bounds->width = MAX(0, (rect.w - DISPLAY_MARGINS) * scale);
    bounds->height = MAX(0, (rect.h - DISPLAY_MARGINS) * scale);

    return true;
}

static bool
is_optimal_size(struct sc_size current_size, struct sc_size content_size) {
    // The size is optimal if we can recompute one dimension of the current
    // size from the other
    return current_size.height == (uint32_t) current_size.width
                                * content_size.height / content_size.width
        || current_size.width == (uint32_t) current_size.height
                               * content_size.width / content_size.height;
}

// return the optimal size of the window, with the following constraints:
//  - it attempts to keep at least one dimension of the current_size (i.e. it
//    crops the black borders)
//  - it keeps the aspect ratio
//  - it scales down to make it fit in the display_size
static struct sc_size
sc_screen_get_optimal_size(struct sc_screen *screen,
                           struct sc_size current_size,
                           struct sc_size content_size,
                           bool within_display_bounds) {
    if (content_size.width == 0 || content_size.height == 0) {
        // avoid division by 0
        return current_size;
    }

    struct sc_size window_size;

    struct sc_size display_size;
    if (!within_display_bounds ||
            !sc_screen_get_preferred_display_bounds(screen, &display_size)) {
        // do not constraint the size
        window_size = current_size;
    } else {
        window_size.width = MIN(current_size.width, display_size.width);
        window_size.height = MIN(current_size.height, display_size.height);
    }

    if (is_optimal_size(window_size, content_size)) {
        return window_size;
    }

    bool keep_width = (uint32_t) content_size.width * window_size.height
                    > (uint32_t) content_size.height * window_size.width;
    if (keep_width) {
        // remove black borders on top and bottom
        window_size.height = (uint32_t) content_size.height * window_size.width
                           / content_size.width;
    } else {
        // remove black borders on left and right (or none at all if it already
        // fits)
        window_size.width = (uint32_t) content_size.width * window_size.height
                          / content_size.height;
    }

    return window_size;
}

// initially, there is no current size, so use the frame size as current size
// req_width and req_height, if not 0, are the sizes requested by the user
static inline struct sc_size
sc_screen_get_initial_optimal_size(struct sc_screen *screen) {
    struct sc_size content_size =
        get_layout_size(screen, screen->content_size);
    uint16_t req_width = screen->req.width;
    uint16_t req_height = screen->req.height;

    struct sc_size window_size;
    if (!req_width && !req_height) {
        window_size = sc_screen_get_optimal_size(screen, content_size,
                                                 content_size, true);
    } else {
        if (req_width) {
            window_size.width = req_width;
        } else {
            // compute from the requested height
            window_size.width = (uint32_t) req_height * content_size.width
                              / content_size.height;
        }
        if (req_height) {
            window_size.height = req_height;
        } else {
            // compute from the requested width
            window_size.height = (uint32_t) req_width * content_size.height
                               / content_size.width;
        }
    }
    return window_size;
}

static inline void
sc_screen_track_resize(struct sc_screen *screen, struct sc_size size) {
    LOGV("Track resize: %" PRIu16 "x%" PRIu16, size.width, size.height);
    screen->resize_tracker.time = sc_tick_now();
    screen->resize_tracker.size = size;
}

static bool
sc_screen_set_texture_from_surface(struct sc_screen *screen,
                                   SDL_Surface *surface) {
    // The current "frame" texture can be discarded
    sc_texture_reset(&screen->tex);

    if (screen->icon_tex) {
        SDL_DestroyTexture(screen->icon_tex);
    }

    screen->icon_tex = SDL_CreateTextureFromSurface(screen->renderer, surface);
    if (!screen->icon_tex) {
        LOGE("Could not create texture from surface: %s", SDL_GetError());
        return false;
    }

    // Once is_icon_active is true, it may never become false again
    screen->is_icon_active = true;

    return true;
}

static inline bool
sc_screen_is_relative_mode(struct sc_screen *screen) {
    // screen->im.mp may be NULL if --no-control
    return screen->im.mp && screen->im.mp->relative_mode;
}

static void
compute_content_rect(struct sc_size window_size, struct sc_size content_size,
                     bool is_icon, enum sc_render_fit render_fit,
                     SDL_FRect *rect) {
    // Only upscale video frames, not icon
    if (is_icon) {
        if (content_size.width <= window_size.width
                && content_size.height <= window_size.height) {
            // Center without upscaling
            rect->x = (window_size.width - content_size.width) / 2.f;
            rect->y = (window_size.height - content_size.height) / 2.f;
            rect->w = content_size.width;
            rect->h = content_size.height;
            return;
        }
    } else if (render_fit == SC_RENDER_FIT_UNSCALED) {
        // Cast to float first because input sizes are unsigned
        float x = ((float) window_size.width - content_size.width) / 2.f;
        float y = ((float) window_size.height - content_size.height) / 2.f;
        rect->x = MAX(0, x);
        rect->y = MAX(0, y);
        rect->w = content_size.width;
        rect->h = content_size.height;
        return;
    } else if (render_fit == SC_RENDER_FIT_STRETCHED) {
        rect->x = 0;
        rect->y = 0;
        rect->w = window_size.width;
        rect->h = window_size.height;
        return;
    }

    assert(is_icon || render_fit == SC_RENDER_FIT_LETTERBOX);

    if (is_optimal_size(window_size, content_size)) {
        rect->x = 0;
        rect->y = 0;
        rect->w = window_size.width;
        rect->h = window_size.height;
        return;
    }

    bool keep_width = (uint32_t) content_size.width * window_size.height
                    > (uint32_t) content_size.height * window_size.width;
    if (keep_width) {
        rect->x = 0;
        rect->w = window_size.width;
        rect->h = (float) window_size.width * content_size.height
                                            / content_size.width;
        rect->y = (window_size.height - rect->h) / 2.f;
    } else {
        rect->y = 0;
        rect->h = window_size.height;
        rect->w = (float) window_size.height * content_size.width
                                             / content_size.height;
        rect->x = (window_size.width - rect->w) / 2.f;
    }
}

static void
sc_screen_update_content_rect(struct sc_screen *screen) {
    struct sc_size window_size = sc_screen_get_window_size(screen);
    if (screen->phone_3d) {
        sc_phone3d_layout(&screen->phone, window_size, screen->content_size);
    }
    compute_content_rect(window_size, screen->content_size,
                         screen->is_icon_active, screen->render_fit,
                         &screen->rect);
}

static void
sc_screen_sync_phone3d(struct sc_screen *screen);

static void
sc_screen_sync_text_input(struct sc_screen *screen);

// The video frame, with what the user has drawn over it
static SDL_Texture *
sc_screen_get_drawn_texture(struct sc_screen *screen) {
    SDL_Texture *texture = sc_texture_get(&screen->tex);
    if (!texture || !screen->phone_3d || !screen->has_phone_tools
            || screen->is_icon_active) {
        return texture;
    }
    return sc_annotations_compose(&screen->phone_tools.annotations,
                                  screen->renderer, texture,
                                  sc_texture_get_frame_size(&screen->tex));
}

static void
sc_screen_schedule_phone3d_tick(struct sc_screen *screen);

static void
sc_screen_run_tool_command(enum sc_phone3d_command command, void *userdata);

static const struct sc_phone3d_tools_callbacks sc_screen_tools_cbs = {
    .on_command = sc_screen_run_tool_command,
};

static void
sc_screen_render_showcase_preview(struct sc_screen *screen);

static void
sc_screen_stop_showcase(struct sc_screen *screen);

// draw the texture in the given rectangle, according to the orientation
static void
sc_screen_draw_content(struct sc_screen *screen, SDL_Texture *texture,
                       SDL_FRect geometry) {
    SDL_Renderer *renderer = screen->renderer;
    enum sc_orientation orientation = screen->orientation;

    const SDL_FRect *srcrect = NULL;
    SDL_FRect frame_rect;
    if (!screen->is_icon_active) {
        struct sc_size frame_size = sc_texture_get_frame_size(&screen->tex);
        frame_rect.x = 0;
        frame_rect.y = 0;
        frame_rect.w = frame_size.width;
        frame_rect.h = frame_size.height;
        srcrect = &frame_rect;
    }

    bool ok = false;
    if (orientation == SC_ORIENTATION_0) {
        // always align to a physical pixel
        geometry.x = (int32_t) geometry.x;
        geometry.y = (int32_t) geometry.y;
        ok = SDL_RenderTexture(renderer, texture, srcrect, &geometry);
    } else {
        unsigned cw_rotation = sc_orientation_get_rotation(orientation);
        double angle = 90 * cw_rotation;

        SDL_FRect *dstrect = NULL;
        SDL_FRect rect;
        if (sc_orientation_is_swap(orientation)) {
            rect.x = geometry.x + (geometry.w - geometry.h) / 2.f;
            rect.y = geometry.y + (geometry.h - geometry.w) / 2.f;
            rect.w = geometry.h;
            rect.h = geometry.w;
            dstrect = &rect;
        } else {
            dstrect = &geometry;
        }

        SDL_FlipMode flip = sc_orientation_is_mirror(orientation)
                              ? SDL_FLIP_HORIZONTAL : 0;

        // always align to a physical pixel
        dstrect->x = (int32_t) dstrect->x;
        dstrect->y = (int32_t) dstrect->y;
        ok = SDL_RenderTextureRotated(renderer, texture, srcrect, dstrect,
                                      angle, NULL, flip);
    }

    if (!ok) {
        LOGE("Could not render texture: %s", SDL_GetError());
    }
}

// render the texture to the renderer
//
// Set the update_content_rect flag if the window or content size may have
// changed, so that the content rectangle is recomputed
static void
sc_screen_render(struct sc_screen *screen, bool update_content_rect) {
    assert(screen->window_shown);

    if (update_content_rect) {
        sc_screen_update_content_rect(screen);
    }

    SDL_Renderer *renderer = screen->renderer;
    struct sc_screen_bg_color bg = screen->bg;
    if (screen->phone_3d) {
        // fully transparent around the phone
        bg.r = bg.g = bg.b = 0;
    }
    SDL_SetRenderDrawColor(renderer, bg.r, bg.g, bg.b, 0);
    sc_sdl_render_clear(renderer);

    SDL_Texture *texture = screen->is_icon_active
                         ? screen->icon_tex
                         : sc_screen_get_drawn_texture(screen);

    if (screen->phone_3d) {
        sc_screen_sync_phone3d(screen);
        sc_screen_sync_text_input(screen);
        screen->phone_ui.orientation = screen->orientation;
        screen->phone_ui.fullscreen =
            SDL_GetWindowFlags(screen->window) & SDL_WINDOW_FULLSCREEN;
        sc_phone3d_ui_prepare(&screen->phone_ui, renderer,
                              sc_screen_get_window_size(screen),
                              screen->phone.landscape);
        sc_screen_render_showcase_preview(screen);

        struct sc_size frame_size;
        if (texture && !screen->is_icon_active) {
            frame_size = sc_texture_get_frame_size(&screen->tex);
        }
        sc_phone3d_render(&screen->phone, renderer, texture,
                          screen->is_icon_active ? NULL : &frame_size,
                          screen->orientation);
        goto end;
    }

    if (!texture) {
        goto end;
    }

    sc_screen_draw_content(screen, texture, screen->rect);

end:
    sc_sdl_render_present(renderer);
    if (screen->phone_3d) {
        sc_screen_schedule_phone3d_tick(screen);
    }
}

static void
sc_screen_request_resize_display(struct sc_screen *screen, uint16_t width,
                                 uint16_t height) {
    assert(screen->flex_display);
    assert(!screen->camera);
    if (sc_orientation_is_swap(screen->orientation)) {
        uint16_t tmp = width;
        width = height;
        height = tmp;
    }

    LOGV("resize_display(%" PRIu16 ", %" PRIu16 ")", width, height);
    sc_controller_resize_display(screen->controller, width, height);
}

static void
sc_screen_on_resize(struct sc_screen *screen, const SDL_WindowEvent *event) {
    // This event can be triggered before the window is shown
    if (!screen->window_shown) {
        return;
    }

    assert(event->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED
            || event->type == SDL_EVENT_WINDOW_RESIZED);

    if (event->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
        sc_screen_render(screen, true);

        if (screen->flex_display) {
            assert(!(event->data1 & ~0xFFFF));
            assert(!(event->data2 & ~0xFFFF));
            uint16_t width = event->data1;
            uint16_t height = event->data2;

            struct sc_resize_tracker *tracker = &screen->resize_tracker;
            if (tracker->time
                    && sc_tick_now() >= tracker->time + SC_TICK_FROM_MS(3000)) {
                // Remove obsolete request
                tracker->time = 0;
            }
            if (tracker->time && tracker->size.width == width
                              && tracker->size.height == height) {
                // This resize event is the result of a previous (recent) resize
                // request triggered by a change in the frame's dimensions.
                LOGV("Ignore local resize: %" PRIu16 "x%" PRIu16,
                     width, height);
                tracker->time = 0;
            } else {
                sc_screen_request_resize_display(screen, width, height);
            }
        }
    }
}

#if defined(__APPLE__) || defined(_WIN32)
# define CONTINUOUS_RESIZING_WORKAROUND
#endif

#ifdef CONTINUOUS_RESIZING_WORKAROUND
// On Windows and MacOS, resizing blocks the event loop, so resizing events are
// not triggered. As a workaround, handle them in an event handler.
//
// <https://bugzilla.libsdl.org/show_bug.cgi?id=2077>
// <https://stackoverflow.com/a/40693139/1987178>
static bool
event_watcher(void *data, SDL_Event *event) {
    struct sc_screen *screen = data;
    assert(screen->video);

    if (event->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED
            || event->type == SDL_EVENT_WINDOW_RESIZED) {
        // In practice, it seems to always be called from the same thread in
        // that specific case. Anyway, it's just a workaround.
        sc_screen_on_resize(screen, &event->window);
    }

    return true;
}
#endif

static bool
sc_screen_frame_sink_open(struct sc_frame_sink *sink,
                          const AVCodecContext *ctx,
                          const struct sc_stream_session *session) {
    assert(ctx->pix_fmt == AV_PIX_FMT_YUV420P);

    struct sc_screen *screen = DOWNCAST(sink);

    if (ctx->width <= 0 || ctx->width > 0xFFFF
            || ctx->height <= 0 || ctx->height > 0xFFFF) {
        LOGE("Invalid video size: %dx%d", ctx->width, ctx->height);
        return false;
    }

    screen->current_session = *session;

    assert(session->video.width && session->video.height);
    if (session->video.width > 0xFFFF || session->video.height > 0xFFFF) {
        LOGE("Size too large: %" PRIu32 "x%" PRIu32, session->video.width,
                                                     session->video.height);
        return false;
    }

    struct sc_size *size = malloc(sizeof(*size));
    if (!size) {
        LOG_OOM();
        return false;
    }
    size->width = session->video.width;
    size->height = session->video.height;

    bool ok = sc_push_event_with_data(SC_EVENT_OPEN_WINDOW, size);
    if (!ok) {
        free(size);
        return false;
    }

#ifndef NDEBUG
    screen->open = true;
#endif

    // nothing to do, the screen is already open on the main thread
    return true;
}

static void
sc_screen_frame_sink_close(struct sc_frame_sink *sink) {
    struct sc_screen *screen = DOWNCAST(sink);
    (void) screen;
#ifndef NDEBUG
    screen->open = false;
#endif

    // nothing to do, the screen lifecycle is not managed by the frame producer
}

static enum sc_sink_result
sc_screen_frame_sink_push(struct sc_frame_sink *sink, const AVFrame *frame) {
    struct sc_screen *screen = DOWNCAST(sink);
    assert(screen->video);

    sc_mutex_lock(&screen->mutex);
    bool previous_skipped = sc_frame_buffer_has_frame(&screen->fb);
    bool ok = sc_frame_buffer_push(&screen->fb, frame);
    screen->prevent_auto_resize = screen->current_session.video.client_resized;
    sc_mutex_unlock(&screen->mutex);
    if (!ok) {
        return SC_SINK_KO;
    }

    if (previous_skipped) {
        sc_fps_counter_add_skipped_frame(&screen->fps_counter);
        // The SC_EVENT_NEW_FRAME triggered for the previous frame will consume
        // this new frame instead
    } else {
        // Post the event on the UI thread
        bool ok = sc_push_event(SC_EVENT_NEW_FRAME);
        if (!ok) {
            return SC_SINK_KO;
        }
    }

    return SC_SINK_OK;
}

static enum sc_sink_result
sc_screen_frame_sink_push_session(struct sc_frame_sink *sink,
                                  const struct sc_stream_session *session) {
    struct sc_screen *screen = DOWNCAST(sink);
    screen->current_session = *session;
    return SC_SINK_OK;
}

// the chosen color of the chosen phone
static const struct sc_phone3d_color *
sc_screen_get_phone3d_color(const struct sc_screen *screen) {
    const struct sc_phone3d_settings *settings = &screen->phone_settings;
    int model = settings->model;
    return &sc_phone3d_models[model].colors[settings->colors[model]];
}

// put a skin of the library on the phone, or remove it if skin is -1
static void
sc_screen_apply_phone3d_skin(struct sc_screen *screen, int skin) {
    SDL_Surface *image = skin < 0 ? NULL
        : sc_phone3d_settings_load_skin(&screen->phone_settings, skin);
    sc_phone3d_ui_set_theme(&screen->phone_ui, image,
                            sc_screen_get_phone3d_color(screen)->frame);
    sc_phone3d_set_skin(&screen->phone, image);
    screen->phone_skin_shown = skin;
}

// put on the phone what is chosen, or what is being tried on
static void
sc_screen_sync_phone3d(struct sc_screen *screen) {
    const struct sc_phone3d_settings *settings = &screen->phone_settings;
    const struct sc_phone3d_ui *ui = &screen->phone_ui;

    int model = ui->preview_model != SC_PHONE3D_NO_PREVIEW
              ? ui->preview_model : settings->model;
    if (screen->phone.model != &sc_phone3d_models[model]) {
        sc_phone3d_set_model(&screen->phone, &sc_phone3d_models[model]);
    }

    // the colors offered are the ones of the chosen model
    int color = ui->preview_color != SC_PHONE3D_NO_PREVIEW
                    && model == settings->model
              ? ui->preview_color : settings->colors[model];
    if (screen->phone.color != color) {
        sc_phone3d_set_color(&screen->phone, color);
    }

    int skin = ui->preview_skin != SC_PHONE3D_NO_PREVIEW
             ? ui->preview_skin : settings->skin;
    if (screen->phone_skin_shown != skin) {
        sc_screen_apply_phone3d_skin(screen, skin);
    }
}

// the search needs the texts even if the device does not
static void
sc_screen_sync_text_input(struct sc_screen *screen) {
    const struct sc_phone3d_ui *ui = &screen->phone_ui;
    bool enabled = screen->text_input
        || (ui->panel == SC_PHONE3D_PANEL_LIST && ui->list.searchable);
    if (enabled == SDL_TextInputActive(screen->window)) {
        return;
    }
    bool ok = enabled ? SDL_StartTextInput(screen->window)
                      : SDL_StopTextInput(screen->window);
    if (!ok) {
        LOGW("Could not change the text input: %s", SDL_GetError());
    }
}

static Uint32 SDLCALL
sc_screen_on_phone3d_timer(void *userdata, SDL_TimerID id, Uint32 interval) {
    (void) userdata;
    (void) id;
    (void) interval;

    bool ok = sc_push_event(SC_EVENT_PHONE3D_TICK);
    (void) ok; // ignore failure
    return 0; // one shot
}

static void
sc_screen_schedule_phone3d_tick(struct sc_screen *screen) {
    uint32_t delay = sc_phone3d_ui_get_step_delay(&screen->phone_ui);
    if (!delay || (screen->phone_tick && screen->phone_tick_delay <= delay)) {
        return;
    }

    if (screen->phone_tick) {
        // an animation starts, do not wait for the pending step
        SDL_RemoveTimer(screen->phone_tick);
    }
    screen->phone_tick = SDL_AddTimer(delay, sc_screen_on_phone3d_timer, NULL);
    screen->phone_tick_delay = delay;
}

static bool
sc_screen_set_showcase_background(struct sc_screen *screen, const char *path,
                                  bool save) {
    SDL_Surface *image = sc_icon_load_image(path);
    if (!image) {
        return false;
    }
    SDL_Texture *texture = SDL_CreateTextureFromSurface(screen->renderer, image);
    if (!texture) {
        SDL_DestroySurface(image);
        return false;
    }
    if (save && screen->phone_settings.dir) {
        char *target = sc_file_build_path(screen->phone_settings.dir,
                                          "showcase-background.png");
        char *temporary = sc_file_build_path(screen->phone_settings.dir,
                                             "showcase-background.tmp.png");
        bool saved = target && temporary && SDL_SavePNG(image, temporary)
                  && !rename(temporary, target);
        if (!saved) {
            LOGW("Could not save the showcase background");
            if (temporary) {
                remove(temporary);
            }
        }
        free(target);
        free(temporary);
        if (!saved) {
            SDL_DestroySurface(image);
            SDL_DestroyTexture(texture);
            return false;
        }
    }
    SDL_DestroySurface(image);
    SDL_DestroyTexture(screen->showcase_background);
    screen->showcase_background = texture;
    return true;
}

static void
sc_screen_init_phone3d(struct sc_screen *screen,
                       const struct sc_screen_params *params) {
    struct sc_phone3d_settings *settings = &screen->phone_settings;
    sc_phone3d_settings_init(settings);

    // the command line takes precedence over the saved choices
    if (params->phone_model) {
        settings->model = sc_phone3d_model_find(params->phone_model);
        assert(settings->model >= 0);
    }
    SDL_Surface *fallback = NULL;
    if (params->phone_skin) {
        int skin = sc_phone3d_settings_add_skin(settings, params->phone_skin);
        settings->skin = skin;
        if (skin < 0) {
            // not in the library, but it may still be displayed
            fallback = sc_icon_load_image(params->phone_skin);
            if (!fallback) {
                LOGW("Could not load the phone skin: %s", params->phone_skin);
            }
        }
    }
    if (params->phone_model || params->phone_skin) {
        sc_phone3d_settings_save(settings);
    }

    sc_phone3d_set_model(&screen->phone, &sc_phone3d_models[settings->model]);
    sc_phone3d_set_color(&screen->phone, settings->colors[settings->model]);
    screen->phone.side_width = settings->buttons ? SC_PHONE3D_UI_WIDTH : 0;
    screen->phone.front_camera =
        settings->toggles[SC_PHONE3D_TOGGLE_FRONT_CAMERA];

    bool control = screen->controller && !screen->camera;
    if (params->always_on_top) {
        settings->toggles[SC_PHONE3D_TOGGLE_ON_TOP] = true;
    }
    settings->toggles[SC_PHONE3D_TOGGLE_SCREEN_OFF] = params->device_screen_off;
    SDL_SetWindowAlwaysOnTop(screen->window,
                             settings->toggles[SC_PHONE3D_TOGGLE_ON_TOP]);

    screen->live_recorder = params->live_recorder;
    screen->live_record_format = params->live_record_format;
    screen->live_record_path = NULL;
    screen->live_record_stopping = false;
    screen->rotate_timer = 0;
    sc_showcase_init(&screen->showcase);
    sc_showcase_init(&screen->showcase_preview);
    screen->showcase_background = NULL;
    if (settings->showcase.background == SC_SHOWCASE_BACKGROUND_IMAGE) {
        char *path = settings->dir
                   ? sc_file_build_path(settings->dir,
                                        "showcase-background.png") : NULL;
        if (!path || !sc_screen_set_showcase_background(screen, path, false)) {
            settings->showcase.background = 0;
        }
        free(path);
    }
    memset(&screen->showcase_touch, 0, sizeof(screen->showcase_touch));
    screen->showcase_recording = false;
    SDL_SetAtomicInt(&screen->showcase_frame_requested, 0);
    SDL_SetAtomicInt(&screen->showcase_frames_skipped, 0);

    sc_phone3d_ui_init(&screen->phone_ui, settings, &screen->phone, control);
    screen->phone_tick = 0;
    if (fallback) {
        sc_phone3d_ui_set_theme(&screen->phone_ui, fallback,
                                sc_screen_get_phone3d_color(screen)->frame);
        sc_phone3d_set_skin(&screen->phone, fallback);
        screen->phone_skin_shown = settings->skin; // -1, nothing to sync
    } else {
        sc_screen_apply_phone3d_skin(screen, settings->skin);
    }
    screen->phone.overlay = sc_phone3d_ui_render;
    screen->phone.overlay_userdata = &screen->phone_ui;

    sc_phone3d_menu_init(&screen->phone_menu, settings, control);

    // they are optional: on failure, the error is logged
    screen->has_phone_tools = control && params->fp
        && sc_phone3d_tools_init(&screen->phone_tools, &screen->phone_ui,
                                 settings, screen->controller, params->fp,
                                 params->serial, screen->window,
                                 &screen->frame_size,
                                 &sc_screen_tools_cbs, screen);
}

char *
sc_screen_get_push_target(const struct sc_screen *screen) {
    return screen->phone_3d && screen->has_phone_tools
         ? sc_phone3d_tools_get_push_target(&screen->phone_tools) : NULL;
}

bool
sc_screen_init(struct sc_screen *screen,
               const struct sc_screen_params *params) {
    screen->controller = params->controller;

    screen->resize_pending = false;
    screen->window_shown = false;
    screen->paused = false;
    screen->resume_frame = NULL;
    screen->orientation = SC_ORIENTATION_0;
    screen->disconnected = false;
    screen->disconnect_started = false;

    screen->video = params->video;
    screen->camera = params->camera;
    screen->window_aspect_ratio_lock = params->window_aspect_ratio_lock;
    screen->render_fit = params->render_fit;
    screen->flex_display = params->flex_display;
    screen->phone_3d = params->phone_3d && params->video;
    sc_phone3d_init(&screen->phone);

    screen->bg.r = (params->background_color >> 16) & 0xFF;
    screen->bg.g = (params->background_color >> 8) & 0xFF;
    screen->bg.b = params->background_color & 0xFF;

    screen->req.x = params->window_x;
    screen->req.y = params->window_y;
    screen->req.width = params->window_width;
    screen->req.height = params->window_height;
    screen->req.fullscreen = params->fullscreen;
    screen->req.start_fps_counter = params->start_fps_counter;

    screen->prevent_auto_resize = false;

    screen->resize_tracker.time = 0;
    screen->resize_tracker.size.width = 0;
    screen->resize_tracker.size.height = 0;

    bool ok = sc_mutex_init(&screen->mutex);
    if (!ok) {
        return false;
    }

    ok = sc_frame_buffer_init(&screen->fb);
    if (!ok) {
        goto error_destroy_mutex;
    }

    if (!sc_fps_counter_init(&screen->fps_counter)) {
        goto error_destroy_frame_buffer;
    }

    if (screen->video) {
        screen->orientation = params->orientation;
        if (screen->orientation != SC_ORIENTATION_0) {
            LOGI("Initial display orientation set to %s",
                 sc_orientation_get_name(screen->orientation));
        }
    }

    // Always create the window hidden to prevent blinking during initialization
    uint32_t window_flags = SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN;
    if (params->always_on_top) {
        window_flags |= SDL_WINDOW_ALWAYS_ON_TOP;
    }
    if (params->window_borderless) {
        window_flags |= SDL_WINDOW_BORDERLESS;
    }
    if (screen->phone_3d) {
        window_flags |= SDL_WINDOW_BORDERLESS | SDL_WINDOW_TRANSPARENT;
    }
    if (params->video) {
        // The window will be shown on first frame
        window_flags |= SDL_WINDOW_RESIZABLE;
    }

    const char *title = params->window_title;
    assert(title);

    int x = SDL_WINDOWPOS_UNDEFINED;
    int y = SDL_WINDOWPOS_UNDEFINED;
    int width = 256;
    int height = 256;
    if (params->window_x != SC_WINDOW_POSITION_UNDEFINED) {
        x = params->window_x;
    }
    if (params->window_y != SC_WINDOW_POSITION_UNDEFINED) {
        y = params->window_y;
    }
    if (params->window_width) {
        width = params->window_width;
    }
    if (params->window_height) {
        height = params->window_height;
    }

    // The window will be positioned and sized on first video frame
    screen->window =
        sc_sdl_create_window(title, x, y, width, height, window_flags);
    if (!screen->window) {
        LOGE("Could not create window: %s", SDL_GetError());
        goto error_destroy_fps_counter;
    }

    // The window has been created with a size in logical units
    struct sc_size size = {
        .width = width,
        .height = height,
    };
    sc_screen_set_window_size(screen, size);

    screen->renderer = SDL_CreateRenderer(screen->window, NULL);
    if (!screen->renderer) {
        LOGE("Could not create renderer: %s", SDL_GetError());
        goto error_destroy_window;
    }

#ifdef SC_DISPLAY_FORCE_OPENGL_CORE_PROFILE
    screen->gl_context = NULL;

    // starts with "opengl"
    const char *renderer_name = SDL_GetRendererName(screen->renderer);
    bool use_opengl = renderer_name && !strncmp(renderer_name, "opengl", 6);
    if (use_opengl) {
        // Persuade macOS to give us something better than OpenGL 2.1.
        // If we create a Core Profile context, we get the best OpenGL version.
        bool ok = SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,
                                      SDL_GL_CONTEXT_PROFILE_CORE);
        if (!ok) {
            LOGW("Could not set a GL Core Profile Context");
        }

        LOGD("Creating OpenGL Core Profile context");
        screen->gl_context = SDL_GL_CreateContext(screen->window);
        if (!screen->gl_context) {
            LOGE("Could not create OpenGL context: %s", SDL_GetError());
            goto error_destroy_renderer;
        }
    }
#endif

    bool mipmaps = params->video && params->mipmaps;
    ok = sc_texture_init(&screen->tex, screen->renderer, mipmaps,
                         params->hwdec_mode);
    if (!ok) {
        goto error_destroy_renderer;
    }

    screen->text_input = params->text_input;
    if (params->text_input) {
        assert(params->kp && params->kp->ops->process_text);
        ok = SDL_StartTextInput(screen->window);
        if (!ok) {
            LOGE("Could not enable text input: %s", SDL_GetError());
            goto error_destroy_texture;
        }
    }

    screen->icon_tex = NULL;
    screen->is_icon_active = false;
    SDL_Surface *icon = sc_icon_load(SC_ICON_FILENAME_WRAPPY);
    if (icon) {
        if (!SDL_SetWindowIcon(screen->window, icon)) {
            LOGW("Could not set window icon: %s", SDL_GetError());
        }

        if (!params->video) {
            screen->content_size.width = icon->w;
            screen->content_size.height = icon->h;
            ok = sc_screen_set_texture_from_surface(screen, icon);
            if (!ok) {
                LOGE("Could not set icon: %s", SDL_GetError());
            }
        }

        sc_icon_destroy(icon);
    } else {
        // not fatal
        LOGE("Could not load icon");

        if (!params->video) {
            // Make sure the content size is initialized
            screen->content_size.width = 256;
            screen->content_size.height = 256;
        }
    }

    screen->frame = av_frame_alloc();
    if (!screen->frame) {
        LOG_OOM();
        goto error_destroy_texture;
    }

    struct sc_input_manager_params im_params = {
        .controller = params->controller,
        .fp = params->fp,
        .screen = screen,
        .kp = params->kp,
        .mp = params->mp,
        .gp = params->gp,
        .camera = params->camera,
        .mouse_bindings = params->mouse_bindings,
        .legacy_paste = params->legacy_paste,
        .clipboard_autosync = params->clipboard_autosync,
        .shortcut_mods = params->shortcut_mods,
    };

    sc_input_manager_init(&screen->im, &im_params);

    // Initialize even if not used for simplicity
    sc_mouse_capture_init(&screen->mc, screen->window, params->shortcut_mods);

#ifdef CONTINUOUS_RESIZING_WORKAROUND
    if (screen->video) {
        ok = SDL_AddEventWatch(event_watcher, screen);
        if (!ok) {
            LOGW("Could not add event watcher for continuous resizing: %s",
                 SDL_GetError());
        }
    }
#endif

    memset(&screen->current_session, 0, sizeof(screen->current_session));

    static const struct sc_frame_sink_ops ops = {
        .open = sc_screen_frame_sink_open,
        .close = sc_screen_frame_sink_close,
        .push = sc_screen_frame_sink_push,
        .push_session = sc_screen_frame_sink_push_session,
    };

    screen->frame_sink.ops = &ops;

#ifndef NDEBUG
    screen->open = false;
#endif

    if (!screen->video) {
        // Show the window immediately
        screen->window_shown = true;
        sc_sdl_show_window(screen->window);

        if (sc_screen_is_relative_mode(screen)) {
            // Capture mouse immediately if video mirroring is disabled
            sc_mouse_capture_set_active(&screen->mc, true);
        }
    }

    if (screen->phone_3d) {
        sc_screen_init_phone3d(screen, params);
    }

    return true;

error_destroy_texture:
    sc_texture_destroy(&screen->tex);
error_destroy_renderer:
#ifdef SC_DISPLAY_FORCE_OPENGL_CORE_PROFILE
    if (screen->gl_context) {
        SDL_GL_DestroyContext(screen->gl_context);
    }
#endif
    SDL_DestroyRenderer(screen->renderer);
error_destroy_window:
    SDL_DestroyWindow(screen->window);
error_destroy_fps_counter:
    sc_fps_counter_destroy(&screen->fps_counter);
error_destroy_frame_buffer:
    sc_frame_buffer_destroy(&screen->fb);
error_destroy_mutex:
    sc_mutex_destroy(&screen->mutex);

    return false;
}

static void
sc_screen_show_initial_window(struct sc_screen *screen) {
    int x = screen->req.x != SC_WINDOW_POSITION_UNDEFINED
          ? screen->req.x : (int) SDL_WINDOWPOS_CENTERED;
    int y = screen->req.y != SC_WINDOW_POSITION_UNDEFINED
          ? screen->req.y : (int) SDL_WINDOWPOS_CENTERED;
    struct sc_point position = {
        .x = x,
        .y = y,
    };

    struct sc_size window_size = sc_screen_get_initial_optimal_size(screen);

    if (screen->flex_display
            && window_size.width == screen->content_size.width
            && window_size.height == screen->content_size.height) {
        // Avoid sending an unnecessary initial "resize display" request to the
        // server if the size has not changed.
        sc_screen_track_resize(screen, window_size);
    }

    assert(is_windowed(screen));
    set_aspect_ratio(screen, screen->content_size);
    sc_screen_set_window_size(screen, window_size);
    sc_sdl_set_window_position(screen->window, position);

    if (screen->req.fullscreen) {
        sc_screen_toggle_fullscreen(screen);
    }

    if (screen->req.start_fps_counter) {
        sc_fps_counter_start(&screen->fps_counter);
    }

    screen->window_shown = true;
    sc_sdl_show_window(screen->window);
    sc_screen_update_content_rect(screen);
}

void
sc_screen_hide_window(struct sc_screen *screen) {
    sc_sdl_hide_window(screen->window);
    screen->window_shown = false;
}

void
sc_screen_interrupt(struct sc_screen *screen) {
    if (screen->phone_3d && screen->has_phone_tools) {
        sc_phone3d_tools_stop(&screen->phone_tools);
    }
    sc_fps_counter_interrupt(&screen->fps_counter);
}

static void
sc_screen_interrupt_disconnect(struct sc_screen *screen) {
    if (screen->disconnect_started) {
        sc_disconnect_interrupt(&screen->disconnect);
    }
}

void
sc_screen_join(struct sc_screen *screen) {
    sc_fps_counter_join(&screen->fps_counter);
    if (screen->disconnect_started) {
        sc_disconnect_join(&screen->disconnect);
    }
}

void
sc_screen_destroy(struct sc_screen *screen) {
#ifndef NDEBUG
    assert(!screen->open);
#endif
#ifdef CONTINUOUS_RESIZING_WORKAROUND
    if (screen->video) {
        SDL_RemoveEventWatch(event_watcher, screen);
    }
#endif
    if (screen->disconnect_started) {
        sc_disconnect_destroy(&screen->disconnect);
    }
    sc_texture_destroy(&screen->tex);
    if (screen->phone_3d) {
        sc_screen_stop_showcase(screen);
        sc_showcase_destroy(&screen->showcase);
        sc_showcase_destroy(&screen->showcase_preview);
        SDL_DestroyTexture(screen->showcase_background);
        if (screen->has_phone_tools) {
            sc_phone3d_tools_destroy(&screen->phone_tools);
        }
        sc_phone3d_menu_destroy(&screen->phone_menu);
        sc_phone3d_ui_destroy(&screen->phone_ui);
        sc_phone3d_settings_destroy(&screen->phone_settings);
        free(screen->live_record_path);
    }
    sc_phone3d_destroy(&screen->phone);
    av_frame_free(&screen->frame);
    if (screen->resume_frame) {
        av_frame_free(&screen->resume_frame);
    }
    sc_frame_buffer_destroy(&screen->fb);
#ifdef SC_DISPLAY_FORCE_OPENGL_CORE_PROFILE
    SDL_GL_DestroyContext(screen->gl_context);
#endif
    // Hardware frames may depend on resources owned by the renderer, so all
    // frames must be released before this point
    SDL_DestroyRenderer(screen->renderer);
    SDL_DestroyWindow(screen->window);
    sc_fps_counter_destroy(&screen->fps_counter);
    sc_mutex_destroy(&screen->mutex);

    SDL_Event event;
    bool has_event =
        sc_dequeue_event(SC_EVENT_DISCONNECTED_ICON_LOADED, &event);
    if (has_event) {
        assert(event.type == SC_EVENT_DISCONNECTED_ICON_LOADED);
        // The event was posted, but not handled, the icon must be freed
        SDL_Surface *dangling_icon = event.user.data1;
        sc_icon_destroy(dangling_icon);
    }

    has_event = sc_dequeue_event(SC_EVENT_OPEN_WINDOW, &event);
    if (has_event) {
        assert(event.type == SC_EVENT_OPEN_WINDOW);
        // The event was posted, but not handled, the size must be freed
        struct sc_size * size = event.user.data1;
        free(size);
    }

    while (sc_dequeue_event(SC_EVENT_DEVICE_TASK_DONE, &event)) {
        sc_device_task_complete(event.user.data1, true);
    }
    while (sc_dequeue_event(SC_EVENT_PHONE3D_FILE_CHOSEN, &event)) {
        SDL_free(event.user.data1);
    }
}

static void
resize_for_content(struct sc_screen *screen, struct sc_size old_content_size,
                   struct sc_size new_content_size) {
    assert(screen->video);

    old_content_size = get_layout_size(screen, old_content_size);
    struct sc_size layout_size = get_layout_size(screen, new_content_size);

    struct sc_size target_size = layout_size;
    if (!screen->flex_display) {
        struct sc_size window_size = sc_screen_get_window_size(screen);
        // Scale proportionally
        target_size.width = (uint32_t) window_size.width * target_size.width
                          / old_content_size.width;
        target_size.height = (uint32_t) window_size.height * target_size.height
                           / old_content_size.height;
    }
    target_size = sc_screen_get_optimal_size(screen, target_size,
                                             layout_size, true);
    assert(is_windowed(screen));
    set_aspect_ratio(screen, new_content_size);
    sc_screen_set_window_size(screen, target_size);
}

static void
set_content_size(struct sc_screen *screen, struct sc_size new_content_size,
                 bool resize) {
    assert(screen->video);

    if (resize) {
        if (is_windowed(screen)) {
            resize_for_content(screen, screen->content_size, new_content_size);
        } else if (screen->flex_display) {
            // Force a display resize, the client cannot resize in fullscreen
            struct sc_size size = sc_screen_get_window_size(screen);
            sc_screen_request_resize_display(screen, size.width, size.height);
        } else if (!screen->resize_pending) {
            // Store the windowed size to be able to compute the optimal size
            // once fullscreen/maximized/minimized are disabled
            screen->windowed_content_size = screen->content_size;
            screen->resize_pending = true;
        }
    }

    screen->content_size = new_content_size;
}

static void
apply_pending_resize(struct sc_screen *screen) {
    assert(screen->video);

    assert(is_windowed(screen));
    if (screen->resize_pending) {
        resize_for_content(screen, screen->windowed_content_size,
                                   screen->content_size);
        screen->resize_pending = false;
    }
}

void
sc_screen_set_orientation(struct sc_screen *screen,
                          enum sc_orientation orientation) {
    assert(screen->video);

    if (orientation == screen->orientation) {
        return;
    }

    struct sc_size new_content_size =
        get_oriented_size(screen->frame_size, orientation);

    set_content_size(screen, new_content_size, true);

    screen->orientation = orientation;
    LOGI("Display orientation set to %s", sc_orientation_get_name(orientation));

    sc_screen_render(screen, true);
}

static bool
sc_screen_apply_frame(struct sc_screen *screen, bool can_resize) {
    assert(screen->video);
    assert(screen->window_shown);

    sc_fps_counter_add_rendered_frame(&screen->fps_counter);

    AVFrame *frame = screen->frame;
    struct sc_size new_frame_size = {frame->width, frame->height};

    if (!new_frame_size.width || !new_frame_size.height) {
        LOGE("Invalid frame size: %" PRIu32 "x%" PRIu32,
             new_frame_size.width, new_frame_size.height);
        return false;
    }

    if (screen->frame_size.width != new_frame_size.width
            || screen->frame_size.height != new_frame_size.height) {

        // frame dimension changed
        screen->frame_size = new_frame_size;

        struct sc_size new_content_size =
            get_oriented_size(new_frame_size, screen->orientation);

        if (screen->flex_display) {
            sc_screen_track_resize(screen, new_content_size);
        }

        set_content_size(screen, new_content_size, can_resize);
        sc_screen_update_content_rect(screen);
    }

    bool ok = sc_texture_prepare(&screen->tex, frame);
    if (!ok) {
        return false;
    }

    ok = sc_texture_update(&screen->tex, frame);
    if (!ok) {
        // The texture creation or update may fail in some cases, for example on
        // Windows with D3D9 when the window is minimized.
        //
        // This is not a fatal error.
        LOGW("Could not update the texture");
        return true;
    }

    sc_screen_render(screen, false);
    return true;
}

static bool
sc_screen_update_frame(struct sc_screen *screen) {
    assert(screen->video);

    if (screen->paused) {
        if (!screen->resume_frame) {
            screen->resume_frame = av_frame_alloc();
            if (!screen->resume_frame) {
                LOG_OOM();
                return false;
            }
        } else {
            av_frame_unref(screen->resume_frame);
        }
        sc_mutex_lock(&screen->mutex);
        sc_frame_buffer_consume(&screen->fb, screen->resume_frame);
        sc_mutex_unlock(&screen->mutex);
        return true;
    }

    av_frame_unref(screen->frame);
    sc_mutex_lock(&screen->mutex);
    sc_frame_buffer_consume(&screen->fb, screen->frame);
    // read with lock held
    bool can_resize = !screen->prevent_auto_resize;
    sc_mutex_unlock(&screen->mutex);
    return sc_screen_apply_frame(screen, can_resize);
}

void
sc_screen_set_paused(struct sc_screen *screen, bool paused) {
    assert(screen->video);

    if (!paused && !screen->paused) {
        // nothing to do
        return;
    }

    if (screen->paused && screen->resume_frame) {
        // If display screen was paused, refresh the frame immediately, even if
        // the new state is also paused.
        av_frame_free(&screen->frame);
        screen->frame = screen->resume_frame;
        screen->resume_frame = NULL;
        bool ok = sc_screen_apply_frame(screen, true);
        if (!ok) {
            LOGE("Resume frame update failed");
        }
    }

    if (!paused) {
        LOGI("Display screen unpaused");
    } else if (!screen->paused) {
        LOGI("Display screen paused");
    } else {
        LOGI("Display screen re-paused");
    }

    screen->paused = paused;
}

void
sc_screen_toggle_fullscreen(struct sc_screen *screen) {
    assert(screen->video);

    bool req_fullscreen =
        !(SDL_GetWindowFlags(screen->window) & SDL_WINDOW_FULLSCREEN);

    bool ok = SDL_SetWindowFullscreen(screen->window, req_fullscreen);
    if (!ok) {
        LOGW("Could not switch fullscreen mode: %s", SDL_GetError());
        return;
    }

    LOGD("Requested %s mode", req_fullscreen ? "fullscreen" : "windowed");
}

void
sc_screen_resize_to_fit(struct sc_screen *screen) {
    assert(screen->video);

    if (!is_windowed(screen)) {
        return;
    }

    if (screen->render_fit == SC_RENDER_FIT_STRETCHED) {
        // nothing to do
        return;
    }

    struct sc_size window_size = sc_screen_get_window_size(screen);

    if (screen->render_fit == SC_RENDER_FIT_UNSCALED) {
        struct sc_size content_size = screen->content_size;
        set_aspect_ratio(screen, content_size);
        sc_screen_set_window_size(screen, content_size);

        float x_offset = 0;
        if (content_size.width < window_size.width) {
            x_offset = (window_size.width - content_size.width) / 2.f;
        }
        float y_offset = 0;
        if (content_size.height < window_size.height) {
            y_offset = (window_size.height - content_size.height) / 2.f;
        }
        assert(x_offset >= 0 && y_offset >= 0);
        if (x_offset || y_offset) {
            // The window position is always expressed in SDL window
            // coordinates
            float scale = sc_sdl_get_window_pixel_density(screen->window);

            struct sc_point pos = sc_sdl_get_window_position(screen->window);
            pos.x += (int32_t) ((x_offset / scale) + 0.5f);
            pos.y += (int32_t) ((y_offset / scale) + 0.5f);
            sc_sdl_set_window_position(screen->window, pos);
        }

        LOGD("Resized to content size: %ux%u", content_size.width,
                                               content_size.height);
        return;
    }

    assert(screen->render_fit == SC_RENDER_FIT_LETTERBOX);

    struct sc_size optimal_size =
        sc_screen_get_optimal_size(screen, window_size,
                                   get_layout_size(screen,
                                                   screen->content_size),
                                   false);

    // Center the window related to the device screen
    assert(optimal_size.width <= window_size.width);
    assert(optimal_size.height <= window_size.height);

    float x_offset = (window_size.width - optimal_size.width) / 2.f;
    float y_offset = (window_size.height - optimal_size.height) / 2.f;

    // The window position is always expressed in SDL window coordinates
    float scale = sc_sdl_get_window_pixel_density(screen->window);

    struct sc_point pos = sc_sdl_get_window_position(screen->window);
    pos.x += (int32_t) ((x_offset / scale) + 0.5f);
    pos.y += (int32_t) ((y_offset / scale) + 0.5f);

    set_aspect_ratio(screen, screen->content_size);
    sc_screen_set_window_size(screen, optimal_size);
    sc_sdl_set_window_position(screen->window, pos);
    LOGD("Resized to optimal size: %ux%u", optimal_size.width,
                                           optimal_size.height);
}

void
sc_screen_resize_to_pixel_perfect(struct sc_screen *screen) {
    assert(screen->video);

    if (!is_windowed(screen)) {
        return;
    }

    struct sc_size content_size = screen->content_size;
    set_aspect_ratio(screen, content_size);
    sc_screen_set_window_size(screen, get_layout_size(screen, content_size));
    LOGD("Resized to pixel-perfect: %ux%u", content_size.width,
                                            content_size.height);
}

static enum sc_phone3d_part
sc_screen_get_phone3d_part(struct sc_screen *screen, float x, float y) {
    float scale = sc_sdl_get_window_pixel_density(screen->window);
    return sc_phone3d_hit(&screen->phone, x * scale, y * scale);
}

static bool
sc_screen_is_shortcut_mod_pressed(struct sc_screen *screen) {
    return sc_shortcut_mods_is_shortcut_mod(screen->im.sdl_shortcut_mods,
                                            SDL_GetModState());
}

static void
sc_screen_press_phone3d_button(struct sc_screen *screen,
                               enum sc_phone3d_part part,
                               enum sc_action action) {
    enum android_keycode keycode;
    switch (part) {
        case SC_PHONE3D_VOLUME_UP:
            keycode = AKEYCODE_VOLUME_UP;
            break;
        case SC_PHONE3D_VOLUME_DOWN:
            keycode = AKEYCODE_VOLUME_DOWN;
            break;
        default:
            assert(part == SC_PHONE3D_POWER);
            keycode = AKEYCODE_POWER;
            break;
    }
    sc_input_manager_press_button(&screen->im, keycode, action);
}

// resize the window around its center
static void
sc_screen_scale_window(struct sc_screen *screen, float factor) {
    if (!is_windowed(screen)) {
        return;
    }

    struct sc_size old_size = sc_sdl_get_window_size(screen->window);
    struct sc_size size = {
        .width = MIN(MAX(old_size.width * factor, 160), 4096),
        .height = MIN(MAX(old_size.height * factor, 160), 4096),
    };
    struct sc_point pos = sc_sdl_get_window_position(screen->window);
    pos.x += (old_size.width - size.width) / 2;
    pos.y += (old_size.height - size.height) / 2;
    sc_sdl_set_window_size(screen->window, size);
    sc_sdl_set_window_position(screen->window, pos);
}

// Change what is around the screen, and resize the window accordingly, keeping
// the scale of the phone
static void
sc_screen_change_phone3d(struct sc_screen *screen,
                         const struct sc_phone3d_model *old_model,
                         const struct sc_phone3d_model *model,
                         float side_width) {
    bool landscape = screen->phone.landscape;
    float old_w;
    float old_h;
    struct sc_phone3d old = screen->phone;
    old.model = old_model;
    sc_phone3d_get_frame_size(&old, landscape, &old_w, &old_h);
    bool same_model = model == old_model;

    if (model != screen->phone.model) {
        sc_phone3d_set_model(&screen->phone, model);
    }
    screen->phone.side_width = side_width;

    if (!screen->window_shown) {
        return;
    }

    if (is_windowed(screen)) {
        float new_w;
        float new_h;
        sc_phone3d_get_frame_size(&screen->phone, landscape, &new_w, &new_h);

        struct sc_size size = sc_sdl_get_window_size(screen->window);
        struct sc_point pos = sc_sdl_get_window_position(screen->window);
        float scale = (float) size.height / old_h;
        struct sc_size new_size = {
            .width = scale * new_w + 0.5f,
            .height = scale * new_h + 0.5f,
        };
        // the phone stays at the same place when the buttons are toggled
        if (!same_model) {
            pos.x += (size.width - new_size.width) / 2;
            pos.y += (size.height - new_size.height) / 2;
        }

        set_aspect_ratio(screen, screen->content_size);
        sc_sdl_set_window_size(screen->window, new_size);
        sc_sdl_set_window_position(screen->window, pos);
    } else {
        set_aspect_ratio(screen, screen->content_size);
    }
}

static void SDLCALL
sc_screen_on_skin_chosen(void *userdata, const char *const *files,
                         int filter) {
    (void) userdata;
    (void) filter;

    if (!files) {
        LOGW("Could not choose an image: %s", SDL_GetError());
        return;
    }
    if (!files[0]) {
        return; // canceled
    }

    // possibly called from another thread
    char *path = SDL_strdup(files[0]);
    if (path && !sc_push_event_with_data(SC_EVENT_PHONE3D_SKIN_CHOSEN, path)) {
        SDL_free(path);
    }
}

static void SDLCALL
sc_screen_on_showcase_image_chosen(void *userdata, const char *const *files,
                                   int filter) {
    (void) userdata;
    (void) filter;
    if (!files || !files[0]) {
        return;
    }
    char *path = SDL_strdup(files[0]);
    if (path && !sc_push_event_with_data(SC_EVENT_SHOWCASE_IMAGE_CHOSEN, path)) {
        SDL_free(path);
    }
}

static void
sc_screen_press_phone3d_key(struct sc_screen *screen,
                            enum android_keycode keycode) {
    sc_input_manager_press_button(&screen->im, keycode, SC_ACTION_DOWN);
    sc_input_manager_press_button(&screen->im, keycode, SC_ACTION_UP);
}

// open a directory in the file manager
static void
sc_screen_open_directory(const char *dir) {
    // the path must be encoded in the URL
    size_t len = strlen(dir);
    char *url = malloc(3 * len + sizeof("file://"));
    if (!url) {
        LOG_OOM();
        return;
    }
    char *out = url + sprintf(url, "file://");
    for (const char *p = dir; *p; ++p) {
        unsigned char c = *p;
        if (SDL_isalnum(c) || strchr("/\\:-_.~", c)) {
            *out++ = c;
        } else {
            out += sprintf(out, "%%%02X", c);
        }
    }
    *out = '\0';

    if (!SDL_OpenURL(url)) {
        LOGW("Could not open the folder: %s", SDL_GetError());
    }
    free(url);
}

static void SDLCALL
sc_screen_on_folder_chosen(void *userdata, const char *const *files,
                           int filter) {
    (void) userdata;
    (void) filter;

    if (!files) {
        LOGW("Could not choose a folder: %s", SDL_GetError());
        return;
    }
    if (!files[0]) {
        return; // canceled
    }

    // possibly called from another thread
    char *path = SDL_strdup(files[0]);
    if (path
            && !sc_push_event_with_data(SC_EVENT_PHONE3D_FOLDER_CHOSEN, path)) {
        SDL_free(path);
    }
}

// Draw what must be captured, and read it back: the device screen at the size
// it is received, alone or in the phone as it is currently rotated
static SDL_Surface *
sc_screen_capture(struct sc_screen *screen, bool frame) {
    SDL_Texture *texture = sc_screen_get_drawn_texture(screen);
    if (!texture || screen->is_icon_active) {
        LOGW("Nothing to capture");
        return NULL;
    }

    struct sc_phone3d *phone = &screen->phone;
    float side_width = phone->side_width;
    void (*overlay)(void *, SDL_Renderer *) = phone->overlay;

    struct sc_size size = screen->content_size;
    if (frame) {
        // without the dock
        phone->side_width = 0;
        phone->overlay = NULL;
        size = sc_phone3d_get_footprint(phone, screen->content_size);
        sc_phone3d_layout(phone, size, screen->content_size);
    }

    SDL_Renderer *renderer = screen->renderer;
    SDL_Surface *image = NULL;
    SDL_Texture *target = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                                            SDL_TEXTUREACCESS_TARGET,
                                            size.width, size.height);
    if (target && SDL_SetRenderTarget(renderer, target)) {
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
        SDL_RenderClear(renderer);
        if (frame) {
            struct sc_size frame_size =
                sc_texture_get_frame_size(&screen->tex);
            sc_phone3d_render(phone, renderer, texture, &frame_size,
                              screen->orientation);
        } else {
            SDL_FRect rect = {0, 0, size.width, size.height};
            sc_screen_draw_content(screen, texture, rect);
        }

        SDL_Surface *pixels = SDL_RenderReadPixels(renderer, NULL);
        if (pixels) {
            image = SDL_ConvertSurface(pixels, SDL_PIXELFORMAT_RGBA32);
            SDL_DestroySurface(pixels);
        }
        SDL_SetRenderTarget(renderer, NULL);
    }
    if (!image) {
        LOGW("Could not capture the screen: %s", SDL_GetError());
    } else if (frame) {
        sc_phone3d_capture_unpremultiply(image);
    }
    SDL_DestroyTexture(target);

    if (frame) {
        phone->side_width = side_width;
        phone->overlay = overlay;
        sc_screen_update_content_rect(screen);
    }
    return image;
}

static void
sc_screen_take_screenshot(struct sc_screen *screen) {
    const struct sc_phone3d_settings *settings = &screen->phone_settings;

    bool ok = false;
    SDL_Surface *image =
        sc_screen_capture(screen, settings->toggles[SC_PHONE3D_TOGGLE_FRAME]);
    char *path = image && settings->captures_dir
               ? sc_phone3d_capture_get_path(settings->captures_dir,
                                             "Screenshot", "png")
               : NULL;
    if (path) {
        ok = sc_phone3d_capture_save(image, path,
                             settings->toggles[SC_PHONE3D_TOGGLE_CLIPBOARD]);
        free(path);
    }
    SDL_DestroySurface(image);

    sc_phone3d_ui_show_toast(&screen->phone_ui,
                             ok ? "Screenshot saved" : "Screenshot failed");
}

static void
sc_screen_set_recording(struct sc_screen *screen, bool recording) {
    sc_phone3d_ui_set_recording(&screen->phone_ui, recording);
    sc_phone3d_menu_set_recording(&screen->phone_menu, recording);
}

static void
sc_screen_toggle_recording(struct sc_screen *screen) {
    struct sc_live_recorder *lr = screen->live_recorder;
    if (screen->live_record_path) {
        // SC_EVENT_LIVE_RECORDER_ENDED will be sent once the file is complete
        screen->live_record_stopping = true;
        // encode the last images
        sc_screen_stop_showcase(screen);
        sc_live_recorder_stop(lr);
        return;
    }

    const struct sc_phone3d_settings *settings = &screen->phone_settings;
    enum sc_record_format format = screen->live_record_format;
    char *path = lr && settings->captures_dir
               ? sc_phone3d_capture_get_path(settings->captures_dir,
                                             "Recording",
                                             format == SC_RECORD_FORMAT_MP4
                                                ? "mp4" : "mkv")
               : NULL;
    if (!path || !sc_live_recorder_start(lr, path, format,
                                 settings->toggles[SC_PHONE3D_TOGGLE_SOUND])) {
        free(path);
        sc_phone3d_ui_show_toast(&screen->phone_ui, "Recording failed");
        return;
    }
    SDL_SetAtomicInt(&screen->showcase_frames_skipped, 0);
    screen->live_record_path = path;
    screen->live_record_stopping = false;
    sc_screen_set_recording(screen, true);

    if (screen->controller) {
        // a recording starts by a key frame, request one
        struct sc_control_msg msg;
        msg.type = SC_CONTROL_MSG_TYPE_RESET_VIDEO;
        if (!sc_controller_push_msg(screen->controller, &msg)) {
            LOGW("Could not request reset video");
        }
    }
}

static void
sc_screen_on_recording_ended(struct sc_screen *screen, bool success) {
    if (!screen->live_record_path) {
        return;
    }
    // it has ended by itself if the showcase is still being encoded
    bool showcase = screen->showcase_recording;
    sc_screen_stop_showcase(screen);
    sc_live_recorder_finish(screen->live_recorder);
    if (!success) {
        SDL_PathInfo info;
        if (SDL_GetPathInfo(screen->live_record_path, &info) && !info.size) {
            // stopped before the first image
            SDL_RemovePath(screen->live_record_path);
        } else {
            LOGW("The recording may be incomplete: %s",
                 screen->live_record_path);
        }
    }
    free(screen->live_record_path);
    screen->live_record_path = NULL;
    sc_screen_set_recording(screen, false);
    const char *message = !success ? "Recording failed"
        : SDL_GetAtomicInt(&screen->showcase_frames_skipped)
            ? "Saved with skipped frames" : "Recording saved";
    sc_phone3d_ui_show_toast(&screen->phone_ui, message);
    if (success && !screen->live_record_stopping && !showcase) {
        // the device has been rotated, continue in another file
        sc_screen_toggle_recording(screen);
    }
    if (screen->window_shown) {
        sc_screen_render(screen, false);
    }
}

// render the showcase as the phone is currently displayed
static bool
sc_screen_render_showcase(struct sc_screen *screen,
                          struct sc_showcase *showcase, struct sc_size size,
                          uint64_t elapsed) {
    SDL_Texture *texture = screen->is_icon_active
                         ? screen->icon_tex
                         : sc_screen_get_drawn_texture(screen);
    struct sc_size frame_size;
    bool has_frame = texture && !screen->is_icon_active;
    if (has_frame) {
        frame_size = sc_texture_get_frame_size(&screen->tex);
    }
    return sc_showcase_render(showcase, screen->renderer, size,
                              &screen->phone_settings.showcase,
                              &screen->showcase_touch, SDL_GetTicks(), elapsed,
                              &screen->phone, screen->content_size, texture,
                              has_frame ? &frame_size : NULL,
                              screen->orientation,
                              screen->showcase_background);
}

static void
sc_screen_render_showcase_preview(struct sc_screen *screen) {
    struct sc_size size = sc_phone3d_ui_get_preview_size(&screen->phone_ui);
    if (!size.width) {
        // free the textures as soon as they are not displayed anymore
        sc_showcase_destroy(&screen->showcase_preview);
        screen->phone_ui.showcase_preview = NULL;
        return;
    }

    uint64_t since = screen->showcase_recording ? screen->showcase_since
                                                : screen->phone_ui.opened_at;
    bool ok = sc_screen_render_showcase(screen, &screen->showcase_preview, size,
                                        SDL_GetTicks() - since);
    screen->phone_ui.showcase_preview =
        ok ? screen->showcase_preview.target : NULL;
}

// remember the touches, to highlight them
static void
sc_screen_track_showcase_touch(struct sc_screen *screen, float x, float y,
                               bool down) {
    struct sc_showcase_touch *touch = &screen->showcase_touch;
    float density = sc_sdl_get_window_pixel_density(screen->window);
    float u, v;
    if (sc_phone3d_unproject(&screen->phone, x * density, y * density, &u,
                             &v)) {
        touch->u = CLAMP(u, 0, 1);
        touch->v = CLAMP(v, 0, 1);
    }
    uint64_t now = SDL_GetTicks();
    if (down && !touch->down) {
        touch->down_at = now;
    } else if (!down) {
        touch->up_at = now;
    }
    touch->down = down;
}

static Uint64 SDLCALL
sc_screen_on_showcase_timer(void *userdata, SDL_TimerID id, Uint64 interval) {
    (void) id;
    struct sc_screen *screen = userdata;
    // if the main thread is late, do not make it worse
    if (SDL_CompareAndSwapAtomicInt(&screen->showcase_frame_requested, 0, 1)) {
        if (!sc_push_event(SC_EVENT_SHOWCASE_FRAME)) {
            SDL_SetAtomicInt(&screen->showcase_frame_requested, 0);
            SDL_AddAtomicInt(&screen->showcase_frames_skipped, 1);
        }
    } else {
        SDL_AddAtomicInt(&screen->showcase_frames_skipped, 1);
    }
    return interval;
}

static void
sc_screen_on_showcase_packet(struct sc_video_encoder *encoder,
                             const AVPacket *packet, void *userdata) {
    (void) encoder;
    struct sc_live_recorder *lr = userdata;
    sc_live_recorder_push_rendered(lr, packet);
}

// add an image to the video
static void
sc_screen_record_showcase_frame(struct sc_screen *screen) {
    if (!screen->showcase_recording
            || !sc_video_encoder_is_ready(&screen->showcase_encoder)) {
        return;
    }

    sc_tick pts = sc_tick_now();
    if (!sc_screen_render_showcase(screen, &screen->showcase,
                                   screen->showcase_size,
                                   SDL_GetTicks() - screen->showcase_since)) {
        return;
    }

    SDL_Renderer *renderer = screen->renderer;
    SDL_Surface *image = NULL;
    if (SDL_SetRenderTarget(renderer, screen->showcase.target)) {
        image = SDL_RenderReadPixels(renderer, NULL);
        SDL_SetRenderTarget(renderer, NULL);
    }
    if (!image) {
        LOGW("Could not read the showcase: %s", SDL_GetError());
        return;
    }
    sc_video_encoder_push(&screen->showcase_encoder, image, pts);
}

static void
sc_screen_start_showcase(struct sc_screen *screen) {
    struct sc_live_recorder *lr = screen->live_recorder;
    const struct sc_phone3d_settings *settings = &screen->phone_settings;
    struct sc_video_encoder *encoder = &screen->showcase_encoder;
    enum sc_record_format format = screen->live_record_format;
    assert(!screen->live_record_path && !screen->showcase_recording);

    char *path = NULL;
    AVCodecParameters *params = NULL;
    if (!lr || !settings->captures_dir) {
        goto error;
    }

    static const struct sc_video_encoder_callbacks cbs = {
        .on_packet = sc_screen_on_showcase_packet,
    };
    struct sc_size size = sc_showcase_get_size(settings->showcase.shape);
    if (!sc_video_encoder_init(encoder, size, SHOWCASE_FPS, &cbs, lr)) {
        goto error;
    }

    path = sc_phone3d_capture_get_path(settings->captures_dir, "Showcase",
                                       format == SC_RECORD_FORMAT_MP4 ? "mp4"
                                                                      : "mkv");
    params = avcodec_parameters_alloc();
    if (!path || !params
            || avcodec_parameters_from_context(params, encoder->ctx) < 0) {
        goto error_destroy_encoder;
    }
    // provided by the config packet
    av_freep(&params->extradata);
    params->extradata_size = 0;

    if (!sc_video_encoder_start(encoder)) {
        goto error_destroy_encoder;
    }
    if (!sc_live_recorder_start_rendered(lr, path, format, params,
                                         encoder->config,
                                 settings->toggles[SC_PHONE3D_TOGGLE_SOUND])) {
        sc_video_encoder_finish(encoder);
        goto error_destroy_encoder;
    }
    avcodec_parameters_free(&params);

    screen->live_record_path = path;
    screen->live_record_stopping = false;
    screen->showcase_recording = true;
    screen->showcase_size = size;
    screen->showcase_since = SDL_GetTicks();
    SDL_SetAtomicInt(&screen->showcase_frames_skipped, 0);
    screen->showcase_timer =
        SDL_AddTimerNS(SDL_NS_PER_SECOND / SHOWCASE_FPS,
                       sc_screen_on_showcase_timer, screen);
    if (!screen->showcase_timer) {
        LOGE("Could not start the showcase timer: %s", SDL_GetError());
        screen->live_record_stopping = true;
        sc_screen_stop_showcase(screen);
        sc_live_recorder_stop(lr);
        sc_phone3d_ui_show_toast(&screen->phone_ui, "Showcase failed");
        return;
    }
    sc_screen_set_recording(screen, true);
    return;

error_destroy_encoder:
    sc_video_encoder_destroy(encoder);
error:
    avcodec_parameters_free(&params);
    free(path);
    sc_phone3d_ui_show_toast(&screen->phone_ui, "Showcase failed");
}

// stop encoding (the file is completed by the recorder)
static void
sc_screen_stop_showcase(struct sc_screen *screen) {
    if (!screen->showcase_recording) {
        return;
    }
    if (screen->showcase_timer) {
        SDL_RemoveTimer(screen->showcase_timer);
        screen->showcase_timer = 0;
    }
    screen->showcase_recording = false;
    sc_video_encoder_finish(&screen->showcase_encoder);
    unsigned encoder_skipped = screen->showcase_encoder.dropped;
    int skipped = SDL_GetAtomicInt(&screen->showcase_frames_skipped);
    if (skipped || encoder_skipped) {
        LOGW("Showcase skipped %d frames while rendering and %u while encoding",
             skipped, encoder_skipped);
        // The encoder count is used only to indicate frame loss to the user.
        if (!skipped) {
            SDL_SetAtomicInt(&screen->showcase_frames_skipped, 1);
        }
    }
    sc_video_encoder_destroy(&screen->showcase_encoder);
    sc_showcase_destroy(&screen->showcase);
}

static Uint32 SDLCALL
sc_screen_on_rotate_timer(void *userdata, SDL_TimerID id, Uint32 interval) {
    (void) userdata;
    (void) id;
    (void) interval;

    bool ok = sc_push_event(SC_EVENT_PHONE3D_ROTATE_TIMEOUT);
    (void) ok; // ignore failure
    return 0; // one shot
}

// switch the device between portrait and landscape
static void
sc_screen_rotate_device(struct sc_screen *screen) {
    assert(screen->controller);
    if (screen->rotate_timer) {
        return; // still rotating
    }

    struct sc_control_msg msg;
    msg.type = SC_CONTROL_MSG_TYPE_ROTATE_DEVICE;
    if (!sc_controller_push_msg(screen->controller, &msg)) {
        LOGW("Could not request device rotation");
        return;
    }

    // the application on the device may refuse to rotate
    screen->rotate_from_landscape = screen->phone.landscape;
    screen->rotate_timer = SDL_AddTimer(1500, sc_screen_on_rotate_timer, NULL);
}

// apply a setting which has just been switched
static void
sc_screen_apply_phone3d_toggle(struct sc_screen *screen,
                               enum sc_phone3d_toggle toggle) {
    bool on = screen->phone_settings.toggles[toggle];
    if (toggle == SC_PHONE3D_TOGGLE_ON_TOP) {
        if (!SDL_SetWindowAlwaysOnTop(screen->window, on)) {
            LOGW("Could not set always on top: %s", SDL_GetError());
        }
    } else if (toggle == SC_PHONE3D_TOGGLE_FRONT_CAMERA) {
        screen->phone.front_camera = on;
    } else if (toggle == SC_PHONE3D_TOGGLE_SCREEN_OFF) {
        assert(screen->controller);
        struct sc_control_msg msg;
        msg.type = SC_CONTROL_MSG_TYPE_SET_DISPLAY_POWER;
        msg.set_display_power.on = !on;
        if (!sc_controller_push_msg(screen->controller, &msg)) {
            LOGW("Could not request 'set screen power mode'");
        }
    }
    // the others are read when they are needed
}

// perform what has been asked from the buttons or from the menu
static void
sc_screen_run_phone3d_action(struct sc_screen *screen,
                             struct sc_phone3d_action action) {
    struct sc_phone3d_settings *settings = &screen->phone_settings;
    struct sc_phone3d_ui *ui = &screen->phone_ui;
    // the settings have changed
    bool changed = false;

    if (screen->has_phone_tools
            && sc_phone3d_tools_run_action(&screen->phone_tools, action)) {
        if (screen->window_shown) {
            sc_screen_render(screen, false);
        }
        return;
    }

    switch (action.type) {
        case SC_PHONE3D_ACTION_NONE:
            break;
        case SC_PHONE3D_ACTION_SELECT_MODEL: {
            assert(action.index >= 0 && action.index < SC_PHONE3D_MODEL_COUNT);
            const struct sc_phone3d_model *old =
                &sc_phone3d_models[settings->model];
            settings->model = action.index;
            sc_screen_change_phone3d(screen, old,
                                     &sc_phone3d_models[action.index],
                                     screen->phone.side_width);
            // the accent color of a bare phone is the one of its frame
            sc_phone3d_ui_set_theme(ui, screen->phone.skin_image,
                                    sc_screen_get_phone3d_color(screen)->frame);
            changed = true;
            break;
        }
        case SC_PHONE3D_ACTION_SELECT_COLOR: {
            const struct sc_phone3d_model *model =
                &sc_phone3d_models[settings->model];
            // the menu may be late on the chosen model
            if (action.index < 0 || action.index >= model->color_count) {
                break;
            }
            settings->colors[settings->model] = action.index;
            sc_phone3d_ui_set_theme(ui, screen->phone.skin_image,
                                    model->colors[action.index].frame);
            changed = true;
            break;
        }
        case SC_PHONE3D_ACTION_SELECT_SKIN:
            if (action.index >= settings->skin_count) {
                break;
            }
            settings->skin = action.index;
            changed = true;
            break;
        case SC_PHONE3D_ACTION_ADD_SKIN: {
            static const SDL_DialogFileFilter filters[] = {
                {"Images", PHONE3D_IMAGE_FILTERS},
            };
            SDL_ShowOpenFileDialog(sc_screen_on_skin_chosen, NULL, NULL,
                                   filters, ARRAY_LEN(filters), NULL, false);
            break;
        }
        case SC_PHONE3D_ACTION_OPEN_SKINS_FOLDER:
            if (settings->skins_dir) {
                sc_screen_open_directory(settings->skins_dir);
            }
            break;
        case SC_PHONE3D_ACTION_SCREENSHOT:
            sc_screen_take_screenshot(screen);
            break;
        case SC_PHONE3D_ACTION_TOGGLE_RECORDING:
            sc_screen_toggle_recording(screen);
            break;
        case SC_PHONE3D_ACTION_TOGGLE_SHOWCASE:
            if (screen->live_record_path) {
                sc_screen_toggle_recording(screen); // stop
            } else {
                sc_screen_start_showcase(screen);
            }
            break;
        case SC_PHONE3D_ACTION_SHOWCASE_SHAPE:
            settings->showcase.shape = action.index;
            changed = true;
            break;
        case SC_PHONE3D_ACTION_SHOWCASE_MOTION:
            settings->showcase.motion = action.index;
            changed = true;
            break;
        case SC_PHONE3D_ACTION_SHOWCASE_TAPS:
            settings->showcase.taps = action.index;
            changed = true;
            break;
        case SC_PHONE3D_ACTION_SHOWCASE_BACKGROUND:
            if (action.index == SC_SHOWCASE_BACKGROUND_IMAGE) {
                static const SDL_DialogFileFilter filters[] = {
                    {"Images", PHONE3D_IMAGE_FILTERS},
                };
                SDL_ShowOpenFileDialog(sc_screen_on_showcase_image_chosen,
                                       NULL, screen->window, filters,
                                       ARRAY_LEN(filters), NULL, false);
            } else {
                settings->showcase.background = action.index;
                changed = true;
            }
            break;
        case SC_PHONE3D_ACTION_TOGGLE:
            assert(action.index >= 0
                    && action.index < SC_PHONE3D_TOGGLE_COUNT);
            settings->toggles[action.index] = !settings->toggles[action.index];
            sc_screen_apply_phone3d_toggle(screen, action.index);
            changed = true;
            break;
        case SC_PHONE3D_ACTION_OPEN_CAPTURES:
            if (settings->captures_dir
                    && SDL_CreateDirectory(settings->captures_dir)) {
                sc_screen_open_directory(settings->captures_dir);
            }
            break;
        case SC_PHONE3D_ACTION_CHOOSE_CAPTURES:
            SDL_ShowOpenFolderDialog(sc_screen_on_folder_chosen, NULL, NULL,
                                     settings->captures_dir, false);
            break;
        case SC_PHONE3D_ACTION_FLIP:
            sc_phone3d_ui_close_panel(ui);
            sc_phone3d_ui_flip(ui);
            break;
        case SC_PHONE3D_ACTION_BACK:
            sc_screen_press_phone3d_key(screen, AKEYCODE_BACK);
            break;
        case SC_PHONE3D_ACTION_HOME:
            sc_screen_press_phone3d_key(screen, AKEYCODE_HOME);
            break;
        case SC_PHONE3D_ACTION_APP_SWITCH:
            sc_screen_press_phone3d_key(screen, AKEYCODE_APP_SWITCH);
            break;
        case SC_PHONE3D_ACTION_ROTATE:
            sc_screen_rotate_device(screen);
            break;
        case SC_PHONE3D_ACTION_POWER:
            sc_screen_press_phone3d_key(screen, AKEYCODE_POWER);
            break;
        case SC_PHONE3D_ACTION_VOLUME_UP:
            sc_screen_press_phone3d_key(screen, AKEYCODE_VOLUME_UP);
            break;
        case SC_PHONE3D_ACTION_VOLUME_DOWN:
            sc_screen_press_phone3d_key(screen, AKEYCODE_VOLUME_DOWN);
            break;
        case SC_PHONE3D_ACTION_TOGGLE_BUTTONS:
            settings->buttons = !settings->buttons;
            sc_phone3d_ui_close_panel(ui);
            sc_screen_change_phone3d(screen,
                                     &sc_phone3d_models[settings->model],
                                     &sc_phone3d_models[settings->model],
                                     settings->buttons ? SC_PHONE3D_UI_WIDTH
                                                       : 0);
            changed = true;
            break;
        case SC_PHONE3D_ACTION_FULLSCREEN:
            sc_screen_toggle_fullscreen(screen);
            break;
        case SC_PHONE3D_ACTION_QUIT: {
            bool ok = sc_push_event(SDL_EVENT_QUIT);
            (void) ok; // the error is logged
            break;
        }
        default:
            // those of the tools, not available
            break;
    }

    if (changed) {
        sc_phone3d_settings_save(settings);
        sc_phone3d_menu_update(&screen->phone_menu, settings);
    }

    if (screen->window_shown) {
        sc_screen_render(screen, true);
    }
}

static bool
sc_screen_save_replay(struct sc_screen *screen, const char *path) {
    const struct sc_phone3d_settings *settings = &screen->phone_settings;
    bool ok = screen->live_recorder
        && sc_live_recorder_save_replay(screen->live_recorder, path,
                                 screen->live_record_format,
                                 settings->toggles[SC_PHONE3D_TOGGLE_SOUND]);
    if (!ok) {
        SDL_RemovePath(path); // a new file, incomplete
    }
    return ok;
}

// a directory containing all what is useful to understand a bug
static void
sc_screen_create_report(struct sc_screen *screen) {
    const char *captures_dir = screen->phone_settings.captures_dir;
    // a path without extension, for the directory
    char *dir = captures_dir ? sc_phone3d_capture_get_path(captures_dir,
                                                           "Bug-report", NULL)
                             : NULL;
    if (!dir || !SDL_CreateDirectory(dir)) {
        free(dir);
        sc_phone3d_ui_show_toast(&screen->phone_ui, "Report failed");
        return;
    }

    SDL_Surface *image = sc_screen_capture(screen, false);
    char *path = sc_file_build_path(dir, "screenshot.png");
    if (image && path) {
        sc_phone3d_capture_save(image, path, false);
    }
    free(path);
    SDL_DestroySurface(image);

    bool mp4 = screen->live_record_format == SC_RECORD_FORMAT_MP4;
    path = sc_file_build_path(dir, mp4 ? "replay.mp4" : "replay.mkv");
    if (path) {
        sc_screen_save_replay(screen, path);
        free(path);
    }

    sc_phone3d_tools_complete_report(&screen->phone_tools, dir);
    free(dir);
}

static void
sc_screen_run_tool_command(enum sc_phone3d_command command, void *userdata) {
    struct sc_screen *screen = userdata;
    switch (command) {
        case SC_PHONE3D_COMMAND_OPEN_CAPTURES: {
            struct sc_phone3d_action action = {
                SC_PHONE3D_ACTION_OPEN_CAPTURES, 0,
            };
            sc_screen_run_phone3d_action(screen, action);
            break;
        }
        case SC_PHONE3D_COMMAND_SAVE_REPLAY: {
            const char *dir = screen->phone_settings.captures_dir;
            bool mp4 = screen->live_record_format == SC_RECORD_FORMAT_MP4;
            char *path = dir ? sc_phone3d_capture_get_path(dir, "Replay",
                                                           mp4 ? "mp4" : "mkv")
                             : NULL;
            bool ok = path && sc_screen_save_replay(screen, path);
            free(path);
            sc_phone3d_ui_show_toast(&screen->phone_ui,
                                     ok ? "Replay saved" : "Replay failed");
            break;
        }
        case SC_PHONE3D_COMMAND_BUG_REPORT:
            sc_screen_create_report(screen);
            break;
        case SC_PHONE3D_COMMAND_OPEN_MACROS: {
            char *dir = sc_phone3d_tools_get_macros_dir(&screen->phone_tools);
            if (dir) {
                sc_screen_open_directory(dir);
                free(dir);
            }
            break;
        }
        case SC_PHONE3D_COMMAND_COPY_TEXT:
            sc_phone3d_tools_copy_text(&screen->phone_tools,
                                       sc_screen_capture(screen, false));
            break;
    }
}

static void
sc_screen_add_phone3d_skin(struct sc_screen *screen, const char *path) {
    int skin = sc_phone3d_settings_add_skin(&screen->phone_settings, path);
    if (skin < 0) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Wrappy",
                                 "This image could not be used as a skin.\n"
                                 "Please choose a PNG, JPEG or WebP file.",
                                 NULL);
        return;
    }

    // the image of a name already there may have been replaced
    sc_phone3d_ui_reset_skins(&screen->phone_ui);
    screen->phone_skin_shown = SC_PHONE3D_NO_PREVIEW;
    struct sc_phone3d_action action = {SC_PHONE3D_ACTION_SELECT_SKIN, skin};
    sc_screen_run_phone3d_action(screen, action);
}

// Handle the events acting on the buttons and on the panel. Return true if the
// event is consumed.
static bool
sc_screen_handle_phone3d_ui_event(struct sc_screen *screen,
                                  const SDL_Event *event) {
    struct sc_phone3d_ui *ui = &screen->phone_ui;
    struct sc_phone3d *phone = &screen->phone;

    // the drags started on the phone or on the screen go on over the buttons
    if (phone->drag != SC_PHONE3D_DRAG_NONE) {
        return false;
    }

    float density = sc_sdl_get_window_pixel_density(screen->window);

    switch (event->type) {
        case SDL_EVENT_MOUSE_BUTTON_DOWN: {
            float x = event->button.x * density;
            float y = event->button.y * density;
            if (event->button.which == SDL_TOUCH_MOUSEID) {
                return false;
            }
            if (!sc_phone3d_ui_captures(ui, x, y)) {
                // the phone may still be rotated while trying things on, but a
                // click beside it closes the sheet
                if (ui->panel != SC_PHONE3D_PANEL_NONE
                        && sc_screen_get_phone3d_part(screen, event->button.x,
                                                      event->button.y)
                            == SC_PHONE3D_OUTSIDE) {
                    sc_phone3d_ui_close_panel(ui);
                    sc_screen_render(screen, false);
                    return true;
                }
                sc_phone3d_ui_interrupt_turn(ui);
                return false;
            }
            if (event->button.button == SDL_BUTTON_LEFT) {
                if (sc_phone3d_ui_press(ui, x, y)) {
                    phone->drag = SC_PHONE3D_DRAG_MOVE;
                    phone->move_x = event->button.x;
                    phone->move_y = event->button.y;
                    phone->moved = false;
                }
                sc_screen_render(screen, false);
            }
            return true;
        }
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            float x = event->button.x * density;
            float y = event->button.y * density;
            if (event->button.button != SDL_BUTTON_LEFT) {
                return sc_phone3d_ui_captures(ui, x, y);
            }
            bool captured = ui->pressed >= 0 || sc_phone3d_ui_captures(ui, x, y);
            struct sc_phone3d_action action = sc_phone3d_ui_release(ui, x, y);
            if (captured) {
                sc_screen_run_phone3d_action(screen, action);
            }
            return captured;
        }
        case SDL_EVENT_MOUSE_MOTION: {
            float x = event->motion.x * density;
            float y = event->motion.y * density;
            if (sc_phone3d_ui_hover(ui, x, y)) {
                sc_screen_render(screen, false);
            }
            return sc_phone3d_ui_captures(ui, x, y);
        }
        case SDL_EVENT_MOUSE_WHEEL: {
            float x = event->wheel.mouse_x * density;
            float y = event->wheel.mouse_y * density;
            if (sc_screen_is_shortcut_mod_pressed(screen)
                    || !sc_phone3d_ui_captures(ui, x, y)) {
                return false;
            }
            sc_phone3d_ui_scroll(ui, event->wheel.x - event->wheel.y);
            sc_screen_render(screen, false);
            return true;
        }
        case SDL_EVENT_WINDOW_MOUSE_LEAVE:
            if (sc_phone3d_ui_hover(ui, -1, -1)) {
                sc_screen_render(screen, false);
            }
            return false;
        case SDL_EVENT_TEXT_INPUT:
            if (!ui->list.searchable || ui->panel != SC_PHONE3D_PANEL_LIST) {
                return false;
            }
            if (sc_phone3d_list_type(&ui->list, event->text.text)) {
                sc_phone3d_ui_open_list(ui); // scroll to the top
                sc_screen_render(screen, false);
            }
            return true;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            if (ui->list.searchable && ui->panel == SC_PHONE3D_PANEL_LIST
                    && event->key.key != SDLK_ESCAPE) {
                // the keyboard is for the search, except the shortcuts
                if (sc_screen_is_shortcut_mod_pressed(screen)) {
                    return false;
                }
                if (event->type != SDL_EVENT_KEY_DOWN) {
                    return true;
                }
                if (event->key.key == SDLK_BACKSPACE
                        && sc_phone3d_list_erase(&ui->list)) {
                    sc_phone3d_ui_open_list(ui);
                    sc_screen_render(screen, false);
                } else if ((event->key.key == SDLK_RETURN
                                || event->key.key == SDLK_KP_ENTER)
                            && ui->list.query[0] && ui->list.shown_count) {
                    struct sc_phone3d_action action = {
                        SC_PHONE3D_ACTION_LIST_ITEM, ui->list.shown[0],
                    };
                    sc_screen_run_phone3d_action(screen, action);
                }
                return true;
            }
            // Escape closes the panel instead of being sent to the device
            if (event->key.key != SDLK_ESCAPE
                    || ui->panel == SC_PHONE3D_PANEL_NONE) {
                return false;
            }
            if (event->type == SDL_EVENT_KEY_DOWN) {
                sc_phone3d_ui_close_panel(ui);
                sc_screen_render(screen, false);
            }
            return true;
        default:
            return false;
    }
}

// Give the clicks on the screen and the keys to the tools which use them. Return
// true if the event is consumed.
static bool
sc_screen_handle_phone3d_tool_event(struct sc_screen *screen,
                                    const SDL_Event *event) {
    if (!screen->has_phone_tools || screen->disconnected) {
        return false;
    }
    struct sc_phone3d_tools *tools = &screen->phone_tools;

    float x;
    float y;
    enum sc_phone3d_pointer type;
    switch (event->type) {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
        case SDL_EVENT_TEXT_INPUT:
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            if (event->type == SDL_EVENT_KEY_DOWN
                    && (sc_screen_is_shortcut_mod_pressed(screen)
                        || screen->phone_ui.panel != SC_PHONE3D_PANEL_NONE)) {
                return false;
            }
            if (!sc_phone3d_tools_handle_key(tools, event)) {
                return false;
            }
            sc_screen_render(screen, false);
            return true;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (event->button.button != SDL_BUTTON_LEFT) {
                return false;
            }
            x = event->button.x;
            y = event->button.y;
            type = event->type == SDL_EVENT_MOUSE_BUTTON_DOWN
                 ? SC_PHONE3D_POINTER_DOWN : SC_PHONE3D_POINTER_UP;
            break;
        case SDL_EVENT_MOUSE_MOTION:
            x = event->motion.x;
            y = event->motion.y;
            type = SC_PHONE3D_POINTER_MOVE;
            break;
        default:
            return false;
    }

    if (!tools->dragging) {
        float density = sc_sdl_get_window_pixel_density(screen->window);
        if (!sc_phone3d_tools_uses_pointer(tools)
                || screen->phone.drag != SC_PHONE3D_DRAG_NONE
                || sc_screen_is_shortcut_mod_pressed(screen)
                || sc_phone3d_ui_captures(&screen->phone_ui, x * density,
                                          y * density)
                || sc_screen_get_phone3d_part(screen, x, y)
                    != SC_PHONE3D_SCREEN) {
            return false;
        }
        if (type != SC_PHONE3D_POINTER_DOWN) {
            // do not hover the device
            return type == SC_PHONE3D_POINTER_MOVE;
        }
    }

    struct sc_size size = screen->frame_size;
    if (!size.width || !size.height) {
        return true;
    }
    struct sc_point p = sc_screen_convert_window_to_frame_coords(screen, x, y);
    SDL_FPoint frame = {(float) p.x / size.width, (float) p.y / size.height};
    SDL_FPoint content;
    float density = sc_sdl_get_window_pixel_density(screen->window);
    sc_phone3d_unproject(&screen->phone, x * density, y * density, &content.x,
                         &content.y);
    sc_phone3d_tools_point(tools, type, frame, content);
    if (type != SC_PHONE3D_POINTER_MOVE
            || !SDL_HasEvent(SDL_EVENT_MOUSE_MOTION)) {
        sc_screen_render(screen, false);
    }
    return true;
}

// Handle the pointer events which act on the 3D phone rather than on the device
// screen. Return true if the event is consumed.
static bool
sc_screen_handle_phone3d_event(struct sc_screen *screen,
                               const SDL_Event *event) {
    struct sc_phone3d *phone = &screen->phone;

    switch (event->type) {
        case SDL_EVENT_MOUSE_BUTTON_DOWN: {
            if (event->button.which == SDL_TOUCH_MOUSEID
                    || phone->drag == SC_PHONE3D_DRAG_SCREEN) {
                return false;
            }

            enum sc_phone3d_part part =
                sc_screen_get_phone3d_part(screen, event->button.x,
                                           event->button.y);
            if (event->button.button != SDL_BUTTON_LEFT) {
                // the other buttons act as shortcuts, wherever they are
                return false;
            }

            if (sc_screen_is_shortcut_mod_pressed(screen)) {
                phone->drag = SC_PHONE3D_DRAG_MOVE;
                phone->move_x = event->button.x;
                phone->move_y = event->button.y;
                phone->moved = false;
                return true;
            }

            if (part == SC_PHONE3D_SCREEN) {
                phone->drag = SC_PHONE3D_DRAG_SCREEN;
                sc_screen_track_showcase_touch(screen, event->button.x,
                                               event->button.y, true);
                return false;
            }

            if (part == SC_PHONE3D_BODY || part == SC_PHONE3D_OUTSIDE) {
                if (event->button.clicks == 2) {
                    sc_phone3d_reset_view(phone);
                    sc_screen_render(screen, false);
                } else {
                    phone->drag = SC_PHONE3D_DRAG_ROTATE;
                }
                return true;
            }

            phone->drag = SC_PHONE3D_DRAG_BUTTON;
            phone->pressed = part;
            sc_screen_press_phone3d_button(screen, part, SC_ACTION_DOWN);
            sc_screen_render(screen, false);
            return true;
        }
        case SDL_EVENT_MOUSE_MOTION:
            switch (phone->drag) {
                case SC_PHONE3D_DRAG_ROTATE:
                    sc_phone3d_rotate(phone, event->motion.xrel,
                                             event->motion.yrel);
                    // if the pointer has already moved further, draw only the
                    // latest position, to not lag behind it
                    if (!SDL_HasEvent(SDL_EVENT_MOUSE_MOTION)) {
                        sc_screen_render(screen, false);
                    }
                    return true;
                case SC_PHONE3D_DRAG_MOVE: {
                    phone->moved = true;
                    // keep the same point of the window under the cursor
                    float x;
                    float y;
                    SDL_GetGlobalMouseState(&x, &y);
                    struct sc_point pos = {
                        .x = x - phone->move_x,
                        .y = y - phone->move_y,
                    };
                    sc_sdl_set_window_position(screen->window, pos);
                    return true;
                }
                case SC_PHONE3D_DRAG_BUTTON:
                    return true;
                case SC_PHONE3D_DRAG_SCREEN:
                    sc_screen_track_showcase_touch(screen, event->motion.x,
                                                   event->motion.y, true);
                    return false;
                default:
                    // do not hover the device from outside its screen
                    return sc_screen_get_phone3d_part(screen, event->motion.x,
                                                      event->motion.y)
                            != SC_PHONE3D_SCREEN;
            }
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            if (event->button.button != SDL_BUTTON_LEFT) {
                return false;
            }

            enum sc_phone3d_drag drag = phone->drag;
            phone->drag = SC_PHONE3D_DRAG_NONE;
            if (drag == SC_PHONE3D_DRAG_ROTATE) {
                sc_phone3d_snap(phone);
                sc_screen_render(screen, false);
            } else if (drag == SC_PHONE3D_DRAG_BUTTON) {
                sc_screen_press_phone3d_button(screen, phone->pressed,
                                               SC_ACTION_UP);
                phone->pressed = SC_PHONE3D_OUTSIDE;
                sc_screen_render(screen, false);
            } else if (drag == SC_PHONE3D_DRAG_MOVE) {
                sc_phone3d_ui_end_move(&screen->phone_ui, phone->moved);
                sc_screen_render(screen, false);
            } else {
                if (drag == SC_PHONE3D_DRAG_SCREEN) {
                    sc_screen_track_showcase_touch(screen, event->button.x,
                                                   event->button.y, false);
                }
                return false;
            }
            return true;
        }
        case SDL_EVENT_MOUSE_WHEEL: {
            if (sc_screen_is_shortcut_mod_pressed(screen)) {
                sc_screen_scale_window(screen,
                                       SDL_powf(1.05f, event->wheel.y));
                return true;
            }

            if (phone->drag == SC_PHONE3D_DRAG_SCREEN
                    || sc_screen_get_phone3d_part(screen, event->wheel.mouse_x,
                                                  event->wheel.mouse_y)
                        == SC_PHONE3D_SCREEN) {
                return false;
            }

            sc_phone3d_rotate(phone, -20 * event->wheel.x,
                                     20 * event->wheel.y);
            if (!SDL_HasEvent(SDL_EVENT_MOUSE_WHEEL)) {
                sc_screen_render(screen, false);
            }
            return true;
        }
        default:
            return false;
    }
}

static void
sc_disconnect_on_icon_loaded(struct sc_disconnect *d, SDL_Surface *icon,
                             void *userdata) {
    (void) d;
    (void) userdata;

    bool ok = sc_push_event_with_data(SC_EVENT_DISCONNECTED_ICON_LOADED, icon);
    if (!ok) {
        sc_icon_destroy(icon);
    }
}

static void
sc_disconnect_on_timeout(struct sc_disconnect *d, void *userdata) {
    (void) d;
    (void) userdata;

    bool ok = sc_push_event(SC_EVENT_DISCONNECTED_TIMEOUT);
    (void) ok; // ignore failure
}

bool
sc_screen_handle_event(struct sc_screen *screen, const SDL_Event *event) {
    switch (event->type) {
        case SC_EVENT_OPEN_WINDOW: {
            struct sc_size *size = event->user.data1;
            assert(size);

            screen->frame_size = *size;
            free(size);
            screen->content_size = get_oriented_size(screen->frame_size,
                                                     screen->orientation);
            sc_screen_show_initial_window(screen);

            if (sc_screen_is_relative_mode(screen)) {
                // Capture mouse on start
                sc_mouse_capture_set_active(&screen->mc, true);
            }

            sc_screen_render(screen, false);
            return true;
        }
        case SC_EVENT_NEW_FRAME: {
            bool ok = sc_screen_update_frame(screen);
            if (!ok) {
                LOGE("Frame update failed");
                return false;
            }
            return true;
        }
        case SDL_EVENT_WINDOW_EXPOSED:
            sc_screen_render(screen, true);
            return true;
        case SC_EVENT_PHONE3D_ACTION:
            assert(screen->phone_3d);
            sc_screen_run_phone3d_action(
                    screen, sc_phone3d_menu_decode(event->user.data1));
            return true;
        case SC_EVENT_PHONE3D_TICK:
            screen->phone_tick = 0;
            sc_phone3d_ui_step(&screen->phone_ui);
            if (screen->window_shown) {
                sc_screen_render(screen, false);
            }
            return true;
        case SC_EVENT_PHONE3D_SKIN_CHOSEN:
            assert(screen->phone_3d);
            sc_screen_add_phone3d_skin(screen, event->user.data1);
            SDL_free(event->user.data1);
            return true;
        case SC_EVENT_PHONE3D_FOLDER_CHOSEN:
            assert(screen->phone_3d);
            if (sc_phone3d_settings_set_captures_dir(&screen->phone_settings,
                                                     event->user.data1)) {
                sc_phone3d_settings_save(&screen->phone_settings);
                sc_phone3d_ui_show_toast(&screen->phone_ui, "Folder changed");
            }
            SDL_free(event->user.data1);
            sc_screen_render(screen, false);
            return true;
        case SC_EVENT_SHOWCASE_IMAGE_CHOSEN:
            if (sc_screen_set_showcase_background(screen, event->user.data1,
                                                   true)) {
                screen->phone_settings.showcase.background =
                    SC_SHOWCASE_BACKGROUND_IMAGE;
                sc_phone3d_settings_save(&screen->phone_settings);
                sc_phone3d_ui_show_toast(&screen->phone_ui,
                                         "Background changed");
            } else {
                sc_phone3d_ui_show_toast(&screen->phone_ui,
                                         "Could not load image");
            }
            SDL_free(event->user.data1);
            sc_screen_render(screen, false);
            return true;
        case SC_EVENT_PHONE3D_ROTATE_TIMEOUT:
            assert(screen->phone_3d);
            screen->rotate_timer = 0;
            if (screen->phone.landscape == screen->rotate_from_landscape) {
                sc_phone3d_ui_show_toast(&screen->phone_ui,
                                         screen->rotate_from_landscape
                                            ? "This app stays in landscape"
                                            : "This app stays in portrait");
                sc_screen_render(screen, false);
            }
            return true;
        case SC_EVENT_DEVICE_TASK_DONE:
            sc_device_task_complete(event->user.data1, false);
            if (screen->window_shown) {
                sc_screen_render(screen, false);
            }
            return true;
        case SC_EVENT_FILE_PROGRESS:
            if (screen->phone_3d && screen->has_phone_tools) {
                sc_phone3d_tools_on_progress(&screen->phone_tools,
                                             event->user.data1);
                if (screen->window_shown) {
                    sc_screen_render(screen, false);
                }
            }
            free(event->user.data1);
            return true;
        case SC_EVENT_PHONE3D_FILE_CHOSEN:
            sc_input_manager_send_file(&screen->im, event->user.data1);
            SDL_free(event->user.data1);
            return true;
        case SC_EVENT_PHONE3D_POLL:
            if (!screen->disconnected) {
                sc_phone3d_tools_poll(&screen->phone_tools);
            }
            return true;
        case SC_EVENT_PHONE3D_MACRO:
        case SC_EVENT_PHONE3D_PAIR:
            if (!screen->disconnected) {
                if (event->type == SC_EVENT_PHONE3D_MACRO) {
                    sc_phone3d_tools_step_macro(&screen->phone_tools);
                } else {
                    sc_phone3d_tools_step_pairing(&screen->phone_tools);
                }
            }
            return true;
        case SC_EVENT_PHONE3D_FOLLOW:
            if (screen->phone_3d && screen->has_phone_tools
                    && screen->window_shown && !screen->disconnected) {
                sc_phone3d_tools_follow(&screen->phone_tools,
                                        event->user.data1);
            }
            free(event->user.data1);
            return true;
        case SC_EVENT_SHOWCASE_FRAME:
            assert(screen->phone_3d);
            SDL_SetAtomicInt(&screen->showcase_frame_requested, 0);
            sc_screen_record_showcase_frame(screen);
            return true;
        case SC_EVENT_LIVE_RECORDER_ENDED:
            assert(screen->phone_3d);
            // data1 is not NULL on success
            sc_screen_on_recording_ended(screen, event->user.data1);
            return true;
// If defined, then the actions are already performed by the event watcher
#ifndef CONTINUOUS_RESIZING_WORKAROUND
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            sc_screen_on_resize(screen, &event->window);
            return true;
#endif
        case SDL_EVENT_WINDOW_RESTORED:
            if (screen->video && is_windowed(screen)) {
                apply_pending_resize(screen);
                sc_screen_render(screen, true);
            }
            return true;
        case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
            LOGD("Switched to fullscreen mode");
            assert(screen->video);
            return true;
        case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
            LOGD("Switched to windowed mode");
            assert(screen->video);
            if (is_windowed(screen)) {
                apply_pending_resize(screen);
                sc_screen_render(screen, true);
            }
            return true;
        case SC_EVENT_DEVICE_DISCONNECTED:
            assert(!screen->disconnected);
            screen->disconnected = true;
            if (!screen->window_shown) {
                // No window open
                return true;
            }

            sc_input_manager_handle_event(&screen->im, event);

            sc_texture_reset(&screen->tex);
            sc_screen_render(screen, true);

            sc_tick deadline = sc_tick_now() + SC_TICK_FROM_SEC(2);
            static const struct sc_disconnect_callbacks cbs = {
                .on_icon_loaded = sc_disconnect_on_icon_loaded,
                .on_timeout = sc_disconnect_on_timeout,
            };
            bool ok =
                sc_disconnect_start(&screen->disconnect, deadline, &cbs, NULL);
            if (ok) {
                screen->disconnect_started = true;
            }

            return true;
    }

    if (sc_screen_is_relative_mode(screen)
            && sc_mouse_capture_handle_event(&screen->mc, event)) {
        // The mouse capture handler consumed the event
        return true;
    }

    if (screen->phone_3d && screen->window_shown
            && !sc_screen_is_relative_mode(screen)
            && (sc_screen_handle_phone3d_tool_event(screen, event)
                || sc_screen_handle_phone3d_ui_event(screen, event)
                || sc_screen_handle_phone3d_event(screen, event))) {
        // The event acted on the 3D phone
        return true;
    }

    sc_input_manager_handle_event(&screen->im, event);
    return true;
}

void
sc_screen_handle_disconnection(struct sc_screen *screen) {
    if (!screen->window_shown) {
        // No window open, quit immediately
        return;
    }

    if (!screen->disconnect_started) {
        // If sc_disconnect_start() failed, quit immediately
        return;
    }

    SDL_Event event;
    while (SDL_WaitEvent(&event)) {
        switch (event.type) {
            case SDL_EVENT_WINDOW_EXPOSED:
                sc_screen_render(screen, true);
                break;
            case SC_EVENT_DISCONNECTED_ICON_LOADED: {
                SDL_Surface *icon_disconnected = event.user.data1;
                assert(icon_disconnected);

                bool ok = sc_screen_set_texture_from_surface(screen,
                                                             icon_disconnected);
                if (ok) {
                    if (!screen->phone_3d) {
                        screen->content_size.width = icon_disconnected->w;
                        screen->content_size.height = icon_disconnected->h;
                    }
                    sc_screen_render(screen, true);
                } else {
                    // not fatal
                    LOGE("Could not set disconnected icon");
                }

                sc_icon_destroy(icon_disconnected);
                break;
            }
            case SC_EVENT_DISCONNECTED_TIMEOUT:
                LOGD("Closing after device disconnection");
                return;
            case SDL_EVENT_QUIT:
                LOGD("User requested to quit");
                sc_screen_interrupt_disconnect(screen);
                return;
            default:
                sc_input_manager_handle_event(&screen->im, &event);
        }
    }
}

bool
sc_screen_content_contains(struct sc_screen *screen, float x, float y) {
    // screen->rect is expressed in physical pixels
    float scale = sc_sdl_get_window_pixel_density(screen->window);
    x *= scale;
    y *= scale;

    if (screen->phone_3d) {
        return !sc_phone3d_ui_captures(&screen->phone_ui, x, y)
            && sc_phone3d_hit(&screen->phone, x, y) == SC_PHONE3D_SCREEN;
    }

    SDL_FRect *r = &screen->rect;
    return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h;
}

struct sc_point
sc_screen_convert_window_to_frame_coords(struct sc_screen *screen,
                                         float wx, float wy) {
    assert(screen->video);

    enum sc_orientation orientation = screen->orientation;

    float scale = sc_sdl_get_window_pixel_density(screen->window);
    wx *= scale;
    wy *= scale;

    int32_t w = screen->content_size.width;
    int32_t h = screen->content_size.height;

    int32_t x;
    int32_t y;
    if (screen->phone_3d) {
        float u;
        float v;
        sc_phone3d_unproject(&screen->phone, wx, wy, &u, &v);
        x = u * w;
        y = v * h;
    } else {
        // screen->rect must be initialized to avoid a division by zero
        assert(screen->rect.w && screen->rect.h);

        x = (wx - screen->rect.x) * w / screen->rect.w;
        y = (wy - screen->rect.y) * h / screen->rect.h;
    }

    struct sc_point result;
    switch (orientation) {
        case SC_ORIENTATION_0:
            result.x = x;
            result.y = y;
            break;
        case SC_ORIENTATION_90:
            result.x = y;
            result.y = w - x;
            break;
        case SC_ORIENTATION_180:
            result.x = w - x;
            result.y = h - y;
            break;
        case SC_ORIENTATION_270:
            result.x = h - y;
            result.y = x;
            break;
        case SC_ORIENTATION_FLIP_0:
            result.x = w - x;
            result.y = y;
            break;
        case SC_ORIENTATION_FLIP_90:
            result.x = h - y;
            result.y = w - x;
            break;
        case SC_ORIENTATION_FLIP_180:
            result.x = x;
            result.y = h - y;
            break;
        default:
            assert(orientation == SC_ORIENTATION_FLIP_270);
            result.x = y;
            result.y = x;
            break;
    }

    return result;
}
