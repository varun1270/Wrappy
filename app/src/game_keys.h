#ifndef SC_GAME_KEYS_H
#define SC_GAME_KEYS_H

#include "common.h"

#include <stdbool.h>
#include <stdint.h>
#include <SDL3/SDL.h>

// Keys of the computer touching the screen of the device, to play games
//
// The positions are normalized, from (0, 0) at the top left corner of the video
// frame to (1, 1) at the bottom right one.

#define SC_GAME_KEYS_MAX 24

struct sc_game_key {
    // SDL_SCANCODE_UNKNOWN for a stick moved by W, A, S and D
    SDL_Scancode scancode;
    float x;
    float y;
    bool down;
};

struct sc_game_keys {
    struct sc_game_key keys[SC_GAME_KEYS_MAX];
    int count;
    unsigned directions; // the keys of the stick currently pressed
};

enum sc_game_keys_action {
    SC_GAME_KEYS_DOWN,
    SC_GAME_KEYS_MOVE,
    SC_GAME_KEYS_UP,
};

// The pointer identifies the finger
typedef void (*sc_game_keys_touch)(enum sc_game_keys_action action, int pointer,
                                   float x, float y, void *userdata);

void
sc_game_keys_init(struct sc_game_keys *keys);

// Add a key, or move it if it is already there
bool
sc_game_keys_add(struct sc_game_keys *keys, SDL_Scancode scancode, float x,
                 float y);

void
sc_game_keys_remove(struct sc_game_keys *keys, int index);

// Return true if this key is used
//
// The ratio is the width of the screen divided by its height.
bool
sc_game_keys_handle(struct sc_game_keys *keys, SDL_Scancode scancode, bool down,
                    float ratio, sc_game_keys_touch touch, void *userdata);

// Release everything
void
sc_game_keys_release(struct sc_game_keys *keys, float ratio,
                     sc_game_keys_touch touch, void *userdata);

const char *
sc_game_keys_get_name(const struct sc_game_key *key);

// A missing file is not an error: there are no keys yet
void
sc_game_keys_load(struct sc_game_keys *keys, const char *path);

bool
sc_game_keys_save(const struct sc_game_keys *keys, const char *path);

#endif
