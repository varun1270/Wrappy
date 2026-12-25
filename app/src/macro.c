#include "macro.h"

#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "util/log.h"

#define HEADER "# Wrappy macro 1\n"

// the messages without any parameter
static const struct {
    enum sc_control_msg_type type;
    const char *name;
} SIMPLE[] = {
    {SC_CONTROL_MSG_TYPE_EXPAND_NOTIFICATION_PANEL, "notifications"},
    {SC_CONTROL_MSG_TYPE_EXPAND_SETTINGS_PANEL, "settings"},
    {SC_CONTROL_MSG_TYPE_COLLAPSE_PANELS, "collapse"},
    {SC_CONTROL_MSG_TYPE_ROTATE_DEVICE, "rotate"},
};

static struct sc_position
scale_position(struct sc_position pos, struct sc_size size) {
    struct sc_position result = {.screen_size = size};
    if (pos.screen_size.width && pos.screen_size.height) {
        result.point.x = SDL_lroundf((float) pos.point.x * size.width
                                        / pos.screen_size.width);
        result.point.y = SDL_lroundf((float) pos.point.y * size.height
                                        / pos.screen_size.height);
    }
    return result;
}

static bool
copy_msg(struct sc_control_msg *dst, const struct sc_control_msg *src,
         struct sc_size size) {
    *dst = *src;
    switch (src->type) {
        case SC_CONTROL_MSG_TYPE_INJECT_TOUCH_EVENT:
            dst->inject_touch_event.position =
                scale_position(src->inject_touch_event.position, size);
            return true;
        case SC_CONTROL_MSG_TYPE_INJECT_SCROLL_EVENT:
            dst->inject_scroll_event.position =
                scale_position(src->inject_scroll_event.position, size);
            return true;
        case SC_CONTROL_MSG_TYPE_INJECT_TEXT:
            dst->inject_text.text = strdup(src->inject_text.text);
            return dst->inject_text.text;
        case SC_CONTROL_MSG_TYPE_START_APP:
            dst->start_app.name = strdup(src->start_app.name);
            return dst->start_app.name;
        case SC_CONTROL_MSG_TYPE_INJECT_KEYCODE:
        case SC_CONTROL_MSG_TYPE_BACK_OR_SCREEN_ON:
            return true;
        default:
            for (unsigned i = 0; i < ARRAY_LEN(SIMPLE); ++i) {
                if (src->type == SIMPLE[i].type) {
                    return true;
                }
            }
            return false;
    }
}

bool
sc_macro_step_init(struct sc_macro_step *step, uint32_t time,
                   const struct sc_control_msg *msg) {
    struct sc_size size = {SC_MACRO_UNITS, SC_MACRO_UNITS};
    step->time = time;
    return copy_msg(&step->msg, msg, size);
}

void
sc_macro_step_destroy(struct sc_macro_step *step) {
    sc_control_msg_destroy(&step->msg);
}

bool
sc_macro_step_get_msg(const struct sc_macro_step *step, struct sc_size size,
                      struct sc_control_msg *msg) {
    return copy_msg(msg, &step->msg, size);
}

// a text on one line
static char *
escape(const char *text) {
    char *result = malloc(2 * strlen(text) + 1);
    if (!result) {
        LOG_OOM();
        return NULL;
    }
    char *out = result;
    for (; *text; ++text) {
        char c = *text;
        if (c == '\\' || c == '\n' || c == '\r') {
            *out++ = '\\';
            c = c == '\n' ? 'n' : c == '\r' ? 'r' : c;
        }
        *out++ = c;
    }
    *out = '\0';
    return result;
}

static char *
unescape(const char *text) {
    char *result = malloc(strlen(text) + 1);
    if (!result) {
        LOG_OOM();
        return NULL;
    }
    char *out = result;
    for (; *text; ++text) {
        char c = *text;
        if (c == '\\' && text[1]) {
            c = *++text;
            c = c == 'n' ? '\n' : c == 'r' ? '\r' : c;
        }
        *out++ = c;
    }
    *out = '\0';
    return result;
}

char *
sc_macro_step_format(const struct sc_macro_step *step) {
    const struct sc_control_msg *msg = &step->msg;
    char *line = NULL;
    int r = -1;
    switch (msg->type) {
        case SC_CONTROL_MSG_TYPE_INJECT_TOUCH_EVENT:
            r = asprintf(&line, "%" PRIu32 " touch %d %d %d %" PRId64
                         " %" PRId32 " %" PRId32 " %.3f",
                         step->time, (int) msg->inject_touch_event.action,
                         (int) msg->inject_touch_event.action_button,
                         (int) msg->inject_touch_event.buttons,
                         (int64_t) msg->inject_touch_event.pointer_id,
                         msg->inject_touch_event.position.point.x,
                         msg->inject_touch_event.position.point.y,
                         msg->inject_touch_event.pressure);
            break;
        case SC_CONTROL_MSG_TYPE_INJECT_SCROLL_EVENT:
            r = asprintf(&line, "%" PRIu32 " scroll %" PRId32 " %" PRId32
                         " %.3f %.3f %d", step->time,
                         msg->inject_scroll_event.position.point.x,
                         msg->inject_scroll_event.position.point.y,
                         msg->inject_scroll_event.hscroll,
                         msg->inject_scroll_event.vscroll,
                         (int) msg->inject_scroll_event.buttons);
            break;
        case SC_CONTROL_MSG_TYPE_INJECT_KEYCODE:
            r = asprintf(&line, "%" PRIu32 " key %d %d %" PRIu32 " %d",
                         step->time, (int) msg->inject_keycode.action,
                         (int) msg->inject_keycode.keycode,
                         msg->inject_keycode.repeat,
                         (int) msg->inject_keycode.metastate);
            break;
        case SC_CONTROL_MSG_TYPE_BACK_OR_SCREEN_ON:
            r = asprintf(&line, "%" PRIu32 " back %d", step->time,
                         (int) msg->back_or_screen_on.action);
            break;
        case SC_CONTROL_MSG_TYPE_INJECT_TEXT:
        case SC_CONTROL_MSG_TYPE_START_APP: {
            bool app = msg->type == SC_CONTROL_MSG_TYPE_START_APP;
            char *text = escape(app ? msg->start_app.name
                                    : msg->inject_text.text);
            if (text) {
                r = asprintf(&line, "%" PRIu32 " %s %s", step->time,
                             app ? "app" : "text", text);
                free(text);
            }
            break;
        }
        default:
            for (unsigned i = 0; i < ARRAY_LEN(SIMPLE); ++i) {
                if (msg->type == SIMPLE[i].type) {
                    r = asprintf(&line, "%" PRIu32 " %s", step->time,
                                 SIMPLE[i].name);
                }
            }
            break;
    }
    if (r == -1) {
        LOG_OOM();
        return NULL;
    }
    return line;
}

bool
sc_macro_step_parse(struct sc_macro_step *step, const char *line) {
    char kind[16];
    int start = 0;
    if (sscanf(line, "%" SCNu32 " %15s%n", &step->time, kind, &start) != 2) {
        return false;
    }
    const char *args = line + start;
    if (*args == ' ') {
        ++args; // the next spaces belong to the text
    }

    struct sc_control_msg *msg = &step->msg;
    memset(msg, 0, sizeof(*msg));
    int action;
    int buttons;
    const struct sc_size size = {SC_MACRO_UNITS, SC_MACRO_UNITS};
    if (!strcmp(kind, "touch")) {
        int action_button;
        int64_t pointer;
        struct sc_point p;
        float pressure;
        if (sscanf(args, "%d %d %d %" SCNd64 " %" SCNd32 " %" SCNd32 " %f",
                   &action, &action_button, &buttons, &pointer, &p.x, &p.y,
                   &pressure) != 7) {
            return false;
        }
        msg->type = SC_CONTROL_MSG_TYPE_INJECT_TOUCH_EVENT;
        msg->inject_touch_event.action = action;
        msg->inject_touch_event.action_button = action_button;
        msg->inject_touch_event.buttons = buttons;
        msg->inject_touch_event.pointer_id = pointer;
        msg->inject_touch_event.position.point = p;
        msg->inject_touch_event.position.screen_size = size;
        msg->inject_touch_event.pressure = CLAMP(pressure, 0, 1);
        return true;
    }
    if (!strcmp(kind, "scroll")) {
        struct sc_point p;
        float h;
        float v;
        if (sscanf(args, "%" SCNd32 " %" SCNd32 " %f %f %d", &p.x, &p.y, &h,
                   &v, &buttons) != 5) {
            return false;
        }
        msg->type = SC_CONTROL_MSG_TYPE_INJECT_SCROLL_EVENT;
        msg->inject_scroll_event.position.point = p;
        msg->inject_scroll_event.position.screen_size = size;
        msg->inject_scroll_event.hscroll = h;
        msg->inject_scroll_event.vscroll = v;
        msg->inject_scroll_event.buttons = buttons;
        return true;
    }
    if (!strcmp(kind, "key")) {
        int keycode;
        uint32_t repeat;
        int metastate;
        if (sscanf(args, "%d %d %" SCNu32 " %d", &action, &keycode, &repeat,
                   &metastate) != 4) {
            return false;
        }
        msg->type = SC_CONTROL_MSG_TYPE_INJECT_KEYCODE;
        msg->inject_keycode.action = action;
        msg->inject_keycode.keycode = keycode;
        msg->inject_keycode.repeat = repeat;
        msg->inject_keycode.metastate = metastate;
        return true;
    }
    if (!strcmp(kind, "back")) {
        if (sscanf(args, "%d", &action) != 1) {
            return false;
        }
        msg->type = SC_CONTROL_MSG_TYPE_BACK_OR_SCREEN_ON;
        msg->back_or_screen_on.action = action;
        return true;
    }
    if (!strcmp(kind, "text")) {
        msg->type = SC_CONTROL_MSG_TYPE_INJECT_TEXT;
        msg->inject_text.text = unescape(args);
        return msg->inject_text.text;
    }
    if (!strcmp(kind, "app")) {
        msg->type = SC_CONTROL_MSG_TYPE_START_APP;
        msg->start_app.name = unescape(args);
        return msg->start_app.name;
    }
    for (unsigned i = 0; i < ARRAY_LEN(SIMPLE); ++i) {
        if (!strcmp(kind, SIMPLE[i].name)) {
            msg->type = SIMPLE[i].type;
            return true;
        }
    }
    return false;
}

void
sc_macro_init(struct sc_macro *macro) {
    macro->steps = NULL;
    macro->count = 0;
    macro->cap = 0;
}

void
sc_macro_destroy(struct sc_macro *macro) {
    for (size_t i = 0; i < macro->count; ++i) {
        sc_macro_step_destroy(&macro->steps[i]);
    }
    free(macro->steps);
    sc_macro_init(macro);
}

bool
sc_macro_push(struct sc_macro *macro, struct sc_macro_step *step) {
    if (macro->count == macro->cap) {
        size_t cap = macro->cap ? 2 * macro->cap : 64;
        struct sc_macro_step *steps =
            realloc(macro->steps, cap * sizeof(*steps));
        if (!steps) {
            LOG_OOM();
            sc_macro_step_destroy(step);
            return false;
        }
        macro->steps = steps;
        macro->cap = cap;
    }
    macro->steps[macro->count++] = *step;
    return true;
}

bool
sc_macro_load(struct sc_macro *macro, const char *path) {
    assert(!macro->count);
    char *content = SDL_LoadFile(path, NULL);
    if (!content) {
        LOGW("Could not read %s: %s", path, SDL_GetError());
        return false;
    }

    uint32_t time = 0;
    bool ok = true;
    char *line = content;
    while (ok && *line) {
        char *next = line + strcspn(line, "\r\n");
        if (*next) {
            *next++ = '\0';
        }
        if (*line && *line != '#') {
            struct sc_macro_step step;
            if (!sc_macro_step_parse(&step, line)) {
                LOGW("Invalid line in %s: %s", path, line);
                ok = false;
                break;
            }
            // never go back in time, even if the file has been edited
            time = MAX(time, step.time);
            step.time = time;
            ok = sc_macro_push(macro, &step);
        }
        line = next;
    }
    SDL_free(content);
    if (!ok) {
        sc_macro_destroy(macro);
    }
    return ok;
}

bool
sc_macro_save(const struct sc_macro *macro, const char *path) {
    SDL_IOStream *io = SDL_IOFromFile(path, "wb");
    if (!io) {
        LOGW("Could not write %s: %s", path, SDL_GetError());
        return false;
    }
    bool ok = SDL_WriteIO(io, HEADER, strlen(HEADER)) == strlen(HEADER);
    for (size_t i = 0; ok && i < macro->count; ++i) {
        char *line = sc_macro_step_format(&macro->steps[i]);
        ok = line && SDL_WriteIO(io, line, strlen(line)) == strlen(line)
                  && SDL_WriteIO(io, "\n", 1) == 1;
        free(line);
    }
    ok &= SDL_CloseIO(io);
    if (!ok) {
        LOGW("Could not write %s", path);
    }
    return ok;
}

// is it the release of what is pressed by the other message?
static bool
is_release(const struct sc_control_msg *down, const struct sc_control_msg *up) {
    if (down->type != up->type) {
        return false;
    }
    if (down->type == SC_CONTROL_MSG_TYPE_INJECT_TOUCH_EVENT) {
        return up->inject_touch_event.action == AMOTION_EVENT_ACTION_UP
            && up->inject_touch_event.pointer_id
                == down->inject_touch_event.pointer_id;
    }
    if (down->type == SC_CONTROL_MSG_TYPE_INJECT_KEYCODE) {
        return up->inject_keycode.action == AKEY_EVENT_ACTION_UP
            && up->inject_keycode.keycode == down->inject_keycode.keycode;
    }
    return up->back_or_screen_on.action == AKEY_EVENT_ACTION_UP;
}

bool
sc_macro_get_release(const struct sc_macro *macro, size_t index, size_t end,
                     struct sc_macro_step *release) {
    assert(index < end && end <= macro->count);
    const struct sc_control_msg *down = &macro->steps[index].msg;
    *release = macro->steps[index];
    if (down->type == SC_CONTROL_MSG_TYPE_INJECT_TOUCH_EVENT
            && down->inject_touch_event.action == AMOTION_EVENT_ACTION_DOWN) {
        release->msg.inject_touch_event.action = AMOTION_EVENT_ACTION_UP;
        release->msg.inject_touch_event.buttons = 0;
        release->msg.inject_touch_event.pressure = 0;
    } else if (down->type == SC_CONTROL_MSG_TYPE_INJECT_KEYCODE
            && down->inject_keycode.action == AKEY_EVENT_ACTION_DOWN) {
        release->msg.inject_keycode.action = AKEY_EVENT_ACTION_UP;
    } else if (down->type == SC_CONTROL_MSG_TYPE_BACK_OR_SCREEN_ON
            && down->back_or_screen_on.action == AKEY_EVENT_ACTION_DOWN) {
        release->msg.back_or_screen_on.action = AKEY_EVENT_ACTION_UP;
    } else {
        return false;
    }
    for (size_t i = index + 1; i < end; ++i) {
        if (is_release(down, &macro->steps[i].msg)) {
            return false;
        }
        if (down->type == SC_CONTROL_MSG_TYPE_INJECT_TOUCH_EVENT
                && macro->steps[i].msg.type == down->type
                && macro->steps[i].msg.inject_touch_event.pointer_id
                    == down->inject_touch_event.pointer_id) {
            // release it where it is, not to swipe
            release->msg.inject_touch_event.position =
                macro->steps[i].msg.inject_touch_event.position;
        }
    }
    return true;
}
