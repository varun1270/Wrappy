#include "common.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>

#include "game_keys.h"
#include "macro.h"

#define FILENAME "test_macro.txt"

static struct sc_control_msg
create_touch(enum android_motionevent_action action, int x, int y) {
    struct sc_control_msg msg = {
        .type = SC_CONTROL_MSG_TYPE_INJECT_TOUCH_EVENT,
        .inject_touch_event = {
            .action = action,
            .action_button = AMOTION_EVENT_BUTTON_PRIMARY,
            .buttons = AMOTION_EVENT_BUTTON_PRIMARY,
            .pointer_id = SC_POINTER_ID_GENERIC_FINGER,
            .position = {{1080, 2400}, {x, y}},
            .pressure = 1,
        },
    };
    return msg;
}

static void
push(struct sc_macro *macro, uint32_t time, struct sc_control_msg msg) {
    struct sc_macro_step step;
    bool ok = sc_macro_step_init(&step, time, &msg);
    assert(ok);
    ok = sc_macro_push(macro, &step);
    assert(ok);
}

static void test_macro(void) {
    struct sc_macro macro;
    sc_macro_init(&macro);
    push(&macro, 0, create_touch(AMOTION_EVENT_ACTION_DOWN, 540, 1200));
    push(&macro, 20, create_touch(AMOTION_EVENT_ACTION_MOVE, -10, 2399));
    push(&macro, 40, create_touch(AMOTION_EVENT_ACTION_UP, 1079, 600));
    struct sc_control_msg text = {
        .type = SC_CONTROL_MSG_TYPE_INJECT_TEXT,
        .inject_text = {.text = (char *) "  a\\b\nc \xC3\xA9"},
    };
    push(&macro, 50, text);
    struct sc_control_msg key = {
        .type = SC_CONTROL_MSG_TYPE_INJECT_KEYCODE,
        .inject_keycode = {
            .action = AKEY_EVENT_ACTION_DOWN,
            .keycode = AKEYCODE_ENTER,
            .metastate = AMETA_SHIFT_ON,
        },
    };
    push(&macro, 60, key);
    struct sc_control_msg simple = {
        .type = SC_CONTROL_MSG_TYPE_ROTATE_DEVICE,
    };
    push(&macro, 70, simple);

    // not an input event
    struct sc_macro_step step;
    struct sc_control_msg other = {.type = SC_CONTROL_MSG_TYPE_RESET_VIDEO};
    assert(!sc_macro_step_init(&step, 0, &other));

    bool ok = sc_macro_save(&macro, FILENAME);
    assert(ok);
    struct sc_macro loaded;
    sc_macro_init(&loaded);
    ok = sc_macro_load(&loaded, FILENAME);
    assert(ok);
    assert(loaded.count == 6);
    assert(loaded.steps[2].time == 40);
    assert(!strcmp(loaded.steps[3].msg.inject_text.text,
                   text.inject_text.text));
    assert(loaded.steps[4].msg.inject_keycode.keycode == AKEYCODE_ENTER);
    assert(loaded.steps[4].msg.inject_keycode.metastate == AMETA_SHIFT_ON);
    assert(loaded.steps[5].msg.type == SC_CONTROL_MSG_TYPE_ROTATE_DEVICE);

    // on the same screen, the positions are exactly the same
    struct sc_size size = {1080, 2400};
    struct sc_control_msg msg;
    ok = sc_macro_step_get_msg(&loaded.steps[1], size, &msg);
    assert(ok);
    assert(msg.inject_touch_event.pointer_id == SC_POINTER_ID_GENERIC_FINGER);
    assert(msg.inject_touch_event.position.point.x == -10);
    assert(msg.inject_touch_event.position.point.y == 2399);
    assert(msg.inject_touch_event.position.screen_size.height == 2400);
    // on another one, they are scaled
    size.width = 720;
    size.height = 1600;
    ok = sc_macro_step_get_msg(&loaded.steps[0], size, &msg);
    assert(ok);
    assert(msg.inject_touch_event.position.point.x == 360);
    assert(msg.inject_touch_event.position.point.y == 800);

    // what must be released if it is interrupted
    struct sc_macro_step release;
    assert(!sc_macro_get_release(&loaded, 0, 3, &release));
    assert(sc_macro_get_release(&loaded, 0, 2, &release));
    assert(release.msg.inject_touch_event.action == AMOTION_EVENT_ACTION_UP);
    assert(release.msg.inject_touch_event.position.point.y
            == loaded.steps[1].msg.inject_touch_event.position.point.y);
    assert(!sc_macro_get_release(&loaded, 1, 2, &release));
    assert(sc_macro_get_release(&loaded, 4, 6, &release));
    assert(release.msg.inject_keycode.action == AKEY_EVENT_ACTION_UP);

    sc_macro_destroy(&loaded);
    sc_macro_destroy(&macro);

    assert(!sc_macro_step_parse(&step, "abc"));
    assert(!sc_macro_step_parse(&step, "12 touch 0 1"));
    assert(!sc_macro_step_parse(&step, "12 unknown"));
    SDL_RemovePath(FILENAME);
}

static char events[256];

static void
on_touch(enum sc_game_keys_action action, int pointer, float x, float y,
         void *userdata) {
    (void) userdata;
    size_t len = strlen(events);
    snprintf(events + len, sizeof(events) - len, "%c%d:%.3f,%.3f ",
             "DMU"[action], pointer, x, y);
}

static void test_game_keys(void) {
    struct sc_game_keys keys;
    sc_game_keys_init(&keys);
    assert(sc_game_keys_add(&keys, SDL_SCANCODE_SPACE, 0.9f, 0.8f));
    assert(sc_game_keys_add(&keys, SDL_SCANCODE_UNKNOWN, 0.2f, 0.5f));
    assert(sc_game_keys_save(&keys, FILENAME));
    sc_game_keys_load(&keys, FILENAME);
    assert(keys.count == 2);
    assert(keys.keys[0].scancode == SDL_SCANCODE_SPACE);

    float ratio = 2;
    assert(!sc_game_keys_handle(&keys, SDL_SCANCODE_E, true, ratio, on_touch,
                                NULL));
    assert(sc_game_keys_handle(&keys, SDL_SCANCODE_SPACE, true, ratio,
                               on_touch, NULL));
    // repeated by the system
    assert(sc_game_keys_handle(&keys, SDL_SCANCODE_SPACE, true, ratio,
                               on_touch, NULL));
    assert(!strcmp(events, "D0:0.900,0.800 "));
    events[0] = '\0';

    sc_game_keys_handle(&keys, SDL_SCANCODE_D, true, ratio, on_touch, NULL);
    sc_game_keys_handle(&keys, SDL_SCANCODE_S, true, ratio, on_touch, NULL);
    sc_game_keys_handle(&keys, SDL_SCANCODE_D, false, ratio, on_touch, NULL);
    // the ratio makes the horizontal move shorter in normalized coordinates
    assert(!strcmp(events, "D1:0.200,0.500 M1:0.265,0.500 "
                           "M1:0.246,0.592 M1:0.200,0.630 "));
    events[0] = '\0';
    sc_game_keys_release(&keys, ratio, on_touch, NULL);
    assert(!strcmp(events, "U0:0.900,0.800 U1:0.200,0.500 "));

    sc_game_keys_remove(&keys, 0);
    assert(keys.count == 1);
    assert(!strcmp(sc_game_keys_get_name(&keys.keys[0]), "WASD"));
    SDL_RemovePath(FILENAME);
}

int main(int argc, char *argv[]) {
    (void) argc;
    (void) argv;

    test_macro();
    test_game_keys();
    return 0;
}
