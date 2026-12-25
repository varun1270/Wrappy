#include "game_keys.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "util/log.h"

// how far the stick is pushed, relative to the smallest side of the screen
#define STICK_RADIUS 0.13f

static const SDL_Scancode DIRECTIONS[] = {
    SDL_SCANCODE_W, SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D,
};

void
sc_game_keys_init(struct sc_game_keys *keys) {
    memset(keys, 0, sizeof(*keys));
}

bool
sc_game_keys_add(struct sc_game_keys *keys, SDL_Scancode scancode, float x,
                 float y) {
    int index = 0;
    while (index < keys->count && keys->keys[index].scancode != scancode) {
        ++index;
    }
    if (index == SC_GAME_KEYS_MAX) {
        return false;
    }
    struct sc_game_key key = {
        .scancode = scancode,
        .x = CLAMP(x, 0, 1),
        .y = CLAMP(y, 0, 1),
    };
    keys->keys[index] = key;
    keys->count = MAX(keys->count, index + 1);
    return true;
}

void
sc_game_keys_remove(struct sc_game_keys *keys, int index) {
    assert(index >= 0 && index < keys->count);
    --keys->count;
    memmove(&keys->keys[index], &keys->keys[index + 1],
            (keys->count - index) * sizeof(keys->keys[0]));
}

static void
move_stick(struct sc_game_keys *keys, int index, unsigned directions,
           float ratio, sc_game_keys_touch touch, void *userdata) {
    struct sc_game_key *stick = &keys->keys[index];
    float dx = !!(directions & 8) - !!(directions & 2);
    float dy = !!(directions & 4) - !!(directions & 1);
    if (dx && dy) {
        dx *= 0.7071f;
        dy *= 0.7071f;
    }
    // the same distance in both directions
    float x = stick->x + dx * STICK_RADIUS * (ratio > 1 ? 1 / ratio : 1);
    float y = stick->y + dy * STICK_RADIUS * (ratio > 1 ? 1 : ratio);
    if (!directions) {
        touch(SC_GAME_KEYS_UP, index, stick->x, stick->y, userdata);
        stick->down = false;
        return;
    }
    if (!stick->down) {
        touch(SC_GAME_KEYS_DOWN, index, stick->x, stick->y, userdata);
        stick->down = true;
    }
    touch(SC_GAME_KEYS_MOVE, index, CLAMP(x, 0, 1), CLAMP(y, 0, 1), userdata);
}

bool
sc_game_keys_handle(struct sc_game_keys *keys, SDL_Scancode scancode, bool down,
                    float ratio, sc_game_keys_touch touch, void *userdata) {
    bool used = false;
    for (int i = 0; i < keys->count; ++i) {
        struct sc_game_key *key = &keys->keys[i];
        if (key->scancode != SDL_SCANCODE_UNKNOWN) {
            if (key->scancode == scancode) {
                used = true;
                if (key->down != down) { // not a repetition
                    key->down = down;
                    touch(down ? SC_GAME_KEYS_DOWN : SC_GAME_KEYS_UP, i, key->x,
                          key->y, userdata);
                }
            }
            continue;
        }
        for (unsigned j = 0; j < ARRAY_LEN(DIRECTIONS); ++j) {
            if (DIRECTIONS[j] != scancode) {
                continue;
            }
            used = true;
            unsigned directions = down ? keys->directions | 1u << j
                                       : keys->directions & ~(1u << j);
            if (directions != keys->directions) {
                keys->directions = directions;
                move_stick(keys, i, directions, ratio, touch, userdata);
            }
        }
    }
    return used;
}

void
sc_game_keys_release(struct sc_game_keys *keys, float ratio,
                     sc_game_keys_touch touch, void *userdata) {
    for (int i = 0; i < keys->count; ++i) {
        struct sc_game_key *key = &keys->keys[i];
        if (!key->down) {
            continue;
        }
        if (key->scancode == SDL_SCANCODE_UNKNOWN) {
            move_stick(keys, i, 0, ratio, touch, userdata);
        } else {
            key->down = false;
            touch(SC_GAME_KEYS_UP, i, key->x, key->y, userdata);
        }
    }
    keys->directions = 0;
}

const char *
sc_game_keys_get_name(const struct sc_game_key *key) {
    return key->scancode == SDL_SCANCODE_UNKNOWN
         ? "WASD" : SDL_GetScancodeName(key->scancode);
}

void
sc_game_keys_load(struct sc_game_keys *keys, const char *path) {
    sc_game_keys_init(keys);
    char *content = SDL_LoadFile(path, NULL);
    if (!content) {
        return;
    }
    char *save = NULL;
    for (char *line = SDL_strtok_r(content, "\r\n", &save); line;
            line = SDL_strtok_r(NULL, "\r\n", &save)) {
        float x;
        float y;
        int start = 0;
        if (*line == '#') {
            continue;
        }
        // the name comes last, it may contain spaces
        if (sscanf(line, "%f %f %n", &x, &y, &start) != 2 || !start) {
            LOGW("Invalid line in %s: %s", path, line);
            continue;
        }
        const char *name = line + start;
        SDL_Scancode scancode = SDL_GetScancodeFromName(name);
        if (scancode != SDL_SCANCODE_UNKNOWN || !strcmp(name, "WASD")) {
            sc_game_keys_add(keys, scancode, x, y);
        }
    }
    SDL_free(content);
}

bool
sc_game_keys_save(const struct sc_game_keys *keys, const char *path) {
    char content[SC_GAME_KEYS_MAX * 64 + 32] = "# Wrappy game keys 1\n";
    for (int i = 0; i < keys->count; ++i) {
        size_t len = strlen(content);
        snprintf(content + len, sizeof(content) - len, "%.4f %.4f %s\n",
                 keys->keys[i].x, keys->keys[i].y,
                 sc_game_keys_get_name(&keys->keys[i]));
    }
    bool ok = SDL_SaveFile(path, content, strlen(content));
    if (!ok) {
        LOGW("Could not write %s: %s", path, SDL_GetError());
    }
    return ok;
}
